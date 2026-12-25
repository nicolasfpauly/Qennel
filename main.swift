import JavaScriptCore
import ImageIO
import Cocoa
import WebKit
import CoreMIDI
import UniformTypeIdentifiers

final class Receiver {
    var buffer = [UInt8]()
    let lock = NSLock()
    func parse(_ bytes:[UInt8]) -> [[UInt8]] {
        lock.lock(); defer { lock.unlock() }
        var messages = [[UInt8]]()
        for b in bytes where b < 248 {
            if b == 240 {buffer = [240]}
            else if !buffer.isEmpty {
                if b == 247 {
                    if buffer.starts(with:[240,0,32,118,125]) {messages.append(buffer+[247])}
                    buffer.removeAll()
                } else if b > 127 || buffer.count >= 4096 {buffer.removeAll()}
                else {buffer.append(b)}
            }
        }
        return messages
    }
}
// Match the physical OP-1, not an exact CoreMIDI display string. MIDI Studio
// names can change when a device is re-enumerated, renamed, or gets a port label.
struct Port {
    let ref: MIDIEndpointRef
    let entity: MIDIEntityRef
    let device: MIDIDeviceRef
    let labels: [String]
    var title: String { labels.first ?? "MIDI \(ref)" }
    var isOriginal: Bool { originalOP1(labels) }
}
func originalOP1(_ labels: [String]) -> Bool {
    let value = labels.joined(separator: " ").lowercased()
        .replacingOccurrences(of: "‑", with: "-")
        .replacingOccurrences(of: "–", with: "-")
        .replacingOccurrences(of: "—", with: "-")
    // Do not send Kennel commands to an OP-1 field, OP-XY, or a generic MIDI device.
    let pattern = "(?<![a-z0-9])op[ _-]*1(?![a-z0-9])"
    return value.range(of: pattern, options: .regularExpression) != nil
        && value.range(of: "(?<![a-z0-9])field(?![a-z0-9])", options: .regularExpression) == nil
}
func stringProperty(_ object: MIDIObjectRef, _ key: CFString) -> String? {
    guard object != 0 else { return nil }
    var str: Unmanaged<CFString>?
    guard MIDIObjectGetStringProperty(object, key, &str) == 0,
          let value = str?.takeRetainedValue() else { return nil }
    let s = (value as String).trimmingCharacters(in: .whitespacesAndNewlines)
    return s.isEmpty ? nil : s
}
func isOffline(_ object: MIDIObjectRef) -> Bool {
    guard object != 0 else { return false }
    var offline: Int32 = 0
    return MIDIObjectGetIntegerProperty(object, kMIDIPropertyOffline, &offline) == 0 && offline != 0
}
func ports(_ source: Bool) -> [Port] {
    var result = [Port]()
    for i in 0..<(source ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations()) {
        let ref = source ? MIDIGetSource(i) : MIDIGetDestination(i)
        guard ref != 0 && !isOffline(ref) else { continue }
        var entity: MIDIEntityRef = 0
        var device: MIDIDeviceRef = 0
        if MIDIEndpointGetEntity(ref, &entity) == 0, entity != 0 {
            _ = MIDIEntityGetDevice(entity, &device)
        }
        guard !isOffline(entity), !isOffline(device) else { continue }
        var labels = [String]()
        for obj in [ref, entity, device] {
            for key in [kMIDIPropertyDisplayName, kMIDIPropertyName, kMIDIPropertyModel] {
                if let name = stringProperty(obj, key), !labels.contains(name) { labels.append(name) }
            }
        }
        result.append(Port(ref: ref, entity: entity, device: device, labels: labels))
    }
    return result
}
func compatiblePair(_ a: Port, _ b: Port) -> Bool {
    guard a.isOriginal, b.isOriginal else { return false }
    // A source and destination with known physical identities must be on the same device.
    if a.device != 0 && b.device != 0 { return a.device == b.device }
    if a.entity != 0 && b.entity != 0 { return a.entity == b.entity }
    return true
}
func choosePair(_ sources: [Port], _ destinations: [Port]) -> (Port, Port)? {
    let pairs = sources.flatMap { a in destinations.filter { compatiblePair(a,$0) }.map { (a,$0) } }
    // Refuse ambiguous pairs, including two plugged-in OP-1s. Never guess.
    if pairs.count == 1 { return pairs[0] }
    // A single same-entity pair is stronger evidence than a generic device label,
    // but do not select it if there are multiple physically identified devices.
    let devicePairs = pairs.filter { $0.0.device != 0 && $0.0.device == $0.1.device }
    let devices = Set(devicePairs.map { $0.0.device })
    let entities = devicePairs.filter { $0.0.entity != 0 && $0.0.entity == $0.1.entity }
    if devices.count == 1 && entities.count == 1 && devicePairs.count == pairs.count { return entities[0] }
    return nil
}
func midiDiagnostic(_ sources: [Port], _ destinations: [Port]) -> String {
    func describe(_ ports: [Port]) -> String {
        if ports.isEmpty { return "aucun" }
        return ports.map { $0.labels.isEmpty ? $0.title : $0.labels.joined(separator: " / ") }.joined(separator: "; ")
    }
    return "Entrées MIDI : " + describe(sources) + "\nSorties MIDI : " + describe(destinations)
}
let server = CommandLine.arguments.contains("--mcp")
final class App:NSObject,NSApplicationDelegate,WKUIDelegate,WKScriptMessageHandlerWithReply,WKNavigationDelegate {
    let lib=Library()
    var armed:(String,Double)?
    var copying=false
    var buildProcess:Process?
    var win:NSWindow!
    var view:WKWebView!
    var client:MIDIClientRef=0, input:MIDIPortRef=0, output:MIDIPortRef=0
    var src:MIDIEndpointRef=0,dst:MIDIEndpointRef=0
    let receiver = Receiver()
    func disconnect() {
        if src != 0 && input != 0 { MIDIPortDisconnectSource(input,src) }
        src=0;dst=0
        receiver.lock.lock(); receiver.buffer.removeAll(); receiver.lock.unlock()
    }
    func resetMIDI() {
        disconnect()
        if input != 0 { MIDIPortDispose(input); input=0 }
        if output != 0 { MIDIPortDispose(output); output=0 }
        if client != 0 { MIDIClientDispose(client); client=0 }
    }
    func connect() -> [String: Any] {
        func bad(_ text: String, retry: Bool=false) -> [String:Any] {
            return ["ok":false, "message":text, "retry":retry]
        }
        if client==0 {
            let status = MIDIClientCreateWithBlock("Qennel" as CFString,&client,{ [weak self] _ in
                DispatchQueue.main.async {
                    guard let self=self,self.src != 0 else{return}
                    // Ignore notifications about unrelated MIDI devices.
                    if !ports(true).contains(where: {$0.ref == self.src}) || !ports(false).contains(where: {$0.ref == self.dst}) {
                        self.disconnect()
                        if !server {self.view.evaluateJavaScript("lostDevice()")}
                    }
                }
            })
            guard status==0 else { client=0; return bad("CoreMIDI : création du client impossible (\(status)).",retry:true) }
        }
        if output==0 {
            let status=MIDIOutputPortCreate(client,"Sortie" as CFString,&output)
            guard status==0 else { output=0;resetMIDI();return bad("CoreMIDI : sortie indisponible (\(status)).",retry:true) }
        }
        if input==0 {
            let status=MIDIInputPortCreateWithBlock(client,"Entrée" as CFString,&input,{ [weak self] packets,_ in
                guard let self=self else{return}
                var bytes=[UInt8]()
                packets.unsafeSequence().forEach { packet in bytes.append(contentsOf:packet.bytes()) }
                for message in self.receiver.parse(bytes) {
                    DispatchQueue.main.async {if server {self.js.objectForKeyedSubscript("receiveMIDI").call(withArguments:[message]);return};self.view.evaluateJavaScript("receiveMIDI(\(message))")}
                }
            })
            guard status==0 else {input=0;resetMIDI();return bad("CoreMIDI : entrée indisponible (\(status)).",retry:true)}
        }
        let a=ports(true), b=ports(false)
        // Reconnect even when endpoint references are reused after a firmware restart.
        disconnect()
        guard let (source,destination)=choosePair(a,b) else {
            let found=a.contains(where:{$0.isOriginal}) || b.contains(where:{$0.isOriginal})
            let reason=found ? "Ports OP-1 incomplets ou ambigus. Branche un seul OP-1 original." : "Aucun OP-1 original détecté par CoreMIDI."
            return bad(reason+"\n"+midiDiagnostic(a,b),retry:!found || !a.contains(where:{$0.isOriginal}) || !b.contains(where:{$0.isOriginal}))
        }
        let status=MIDIPortConnectSource(input,source.ref,nil)
        guard status==0 else {resetMIDI();return bad("CoreMIDI : connexion de l’entrée refusée (\(status)).\n"+midiDiagnostic(a,b),retry:true)}
        src=source.ref;dst=destination.ref
        return ["ok":true,"message":"MIDI : "+source.title+" ↔ "+destination.title]
    }
    func userContentController(_ controller:WKUserContentController,didReceive message:WKScriptMessage,replyHandler reply:@escaping (Any?,String?)->Void){
        guard message.frameInfo.isMainFrame else{return reply(nil,"Accès refusé")}
        send(message.body,reply:reply)
    }
    func send(_ body:Any,reply:@escaping (Any?,String?)->Void){
        if let req=body as? Obj,req["op"] != nil{
            do{return reply(try dev(req),nil)}catch{return reply(nil,error.localizedDescription)}
        }
        if body as? String == "connect" {return reply(connect(),nil)}
        if !server, let payload=body as? [String:String],let png=payload["png"],let data=Data(base64Encoded:png), data.starts(with:[137,80,78,71,13,10,26,10]){
            let panel=NSSavePanel()
            panel.allowedContentTypes=[.png]
            panel.nameFieldStringValue="OP-1-\(Int(Date().timeIntervalSince1970)).png"
            panel.beginSheetModal(for:win){ r in
                guard r == .OK,let url=panel.url else{return reply(false,nil)}
                do{try data.write(to:url,options:.atomic);reply(true,nil)}
                catch{reply(nil,error.localizedDescription)}
            }
            return
        }
        guard let raw=body as? [Int], (9...96).contains(raw.count),raw.starts(with:[240,0,32,118,125]),(server ? [1,7,8,15,19].contains(raw[5]) : ((1...11).contains(raw[5]) || [15,19].contains(raw[5]))),raw.last==247,raw.dropFirst().dropLast().allSatisfy({(0...127).contains($0)}),dst != 0 else{return reply(nil,"OP-1 déconnecté ou message invalide.")}
        var list=MIDIPacketList()
        let status:OSStatus=withUnsafeMutablePointer(to:&list){ ptr in
            let start=MIDIPacketListInit(ptr)
            _ = MIDIPacketListAdd(ptr,MemoryLayout<MIDIPacketList>.size,start,0,raw.count,raw.map{UInt8($0)})
            return MIDISend(output,dst,ptr)
        }
        reply(status==0,status==0 ? nil:"Échec de l’envoi CoreMIDI (\(status)).")
    }
    func webView(_ webView:WKWebView,runOpenPanelWith parameters:WKOpenPanelParameters,initiatedByFrame frame:WKFrameInfo,completionHandler:@escaping ([URL]?)->Void){
        let p=NSOpenPanel()
        p.allowsMultipleSelection = parameters.allowsMultipleSelection
        p.allowedContentTypes=[UTType(filenameExtension:"knl") ?? .data]
        p.beginSheetModal(for:win){r in completionHandler(r == .OK ? p.urls:nil)}
    }
    func webView(_ webView:WKWebView,decidePolicyFor action:WKNavigationAction,decisionHandler:@escaping(WKNavigationActionPolicy)->Void){
        decisionHandler(action.request.url?.absoluteString == "about:blank" ? .allow:.cancel)
    }
    func applicationDidFinishLaunching(_ notification:Notification){
        let menu=NSMenu()
        for (name,items) in [("Qennel",[("Quitter Qennel","terminate:","q"),("Fermer","performClose:","w")]),("Édition",[("Couper","cut:","x"),("Copier","copy:","c"),("Coller","paste:","v"),("Tout sélectionner","selectAll:","a")])]{
            let sub=NSMenu(title:name)
            menu.addItem(withTitle:name,action:nil,keyEquivalent:"").submenu=sub
            for (label,action,key) in items {sub.addItem(withTitle:label,action:NSSelectorFromString(action),keyEquivalent:key)}
        }
        NSApp.mainMenu=menu
        let cfg=WKWebViewConfiguration()
        cfg.websiteDataStore = .nonPersistent()
        cfg.userContentController.addScriptMessageHandler(self,contentWorld:.page,name:"midi")
        view=WKWebView(frame:.zero,configuration:cfg)
        view.uiDelegate=self;view.navigationDelegate=self
        win=NSWindow(contentRect:NSRect(x:0,y:0,width:940,height:710),styleMask:[.titled,.closable,.miniaturizable,.resizable],backing:.buffered,defer:false)
        win.title="Qennel";win.contentView=view;win.minSize=NSSize(width:470,height:480);win.center()
        let html=try! String(contentsOf:Bundle.main.url(forResource:"Qennel",withExtension:"html")!,encoding:.utf8)
        view.loadHTMLString(html,baseURL:nil)
        if server {return}
        if ["waiting","copying","ejecting"].contains(lib.status["phase"] as? String ?? "") {try? lib.record("interrupted",lib.status["id"] as? String ?? "")}
        Timer.scheduledTimer(withTimeInterval:1,repeats:true){[weak self] _ in self?.monitor()}
        win.makeKeyAndOrderFront(nil);NSApp.activate(ignoringOtherApps:true)
    }
    let js = JSContext()!
    func startServer(){
        js.exceptionHandler = { _,e in
            FileHandle.standardError.write(Data((String(describing:e)+"\n").utf8))
            exit(1)
        }
        func bind(_ name:String,_ block:Any){js.setObject(block,forKeyedSubscript:name as NSString)}
        bind("nativeSend", { (body:Any) -> Any in
            var answer:Any = false
            self.send(body){value,error in answer = error ?? value ?? false}
            return answer
        } as @convention(block) (Any)->Any)
        bind("utf8",{ (bytes:[UInt8]) in String(decoding:bytes,as:UTF8.self) } as @convention(block) ([UInt8])->String)
        bind("png",{ (bytes:[UInt8],w:Int,h:Int) -> String in
            guard w>0,h>0,w<=512,h<=256,bytes.count==w*h*4,
                let provider=CGDataProvider(data:Data(bytes) as CFData),
                let image=CGImage(width:w,height:h,bitsPerComponent:8,bitsPerPixel:32,bytesPerRow:w*4,space:CGColorSpace(name:CGColorSpace.sRGB)!,bitmapInfo:CGBitmapInfo(rawValue:CGImageAlphaInfo.last.rawValue),provider:provider,decode:nil,shouldInterpolate:false,intent:.defaultIntent) else{return ""}
            let data=NSMutableData()
            guard let dest=CGImageDestinationCreateWithData(data,"public.png" as CFString,1,nil) else{return ""}
            CGImageDestinationAddImage(dest,image,nil)
            return CGImageDestinationFinalize(dest) ? (data as Data).base64EncodedString() : ""
        } as @convention(block) ([UInt8],Int,Int)->String)
        bind("schedule",{ (id:Int,ms:Int) in
            DispatchQueue.main.asyncAfter(deadline:.now() + .milliseconds(ms)){
                self.js.objectForKeyedSubscript("tick").call(withArguments:[id])
            }
        } as @convention(block) (Int,Int)->Void)
        bind("outputLine",{ (line:String) in
            if !line.isEmpty {FileHandle.standardOutput.write(Data((line+"\n").utf8))}
            self.readRequest()
        } as @convention(block) (String)->Void)
        let html=try! String(contentsOf:Bundle.main.url(forResource:"Qennel",withExtension:"html")!,encoding:.utf8)
        js.evaluateScript(try! String(contentsOf:Bundle.main.url(forResource:"headless",withExtension:"js")!,encoding:.utf8))
        js.evaluateScript(html.components(separatedBy:"<script>")[1].components(separatedBy:"</script>")[0])
        if CommandLine.arguments.contains("--check-png"){
            let ok=js.evaluateScript("new ImageData(Uint8Array.of(255,0,0,255),1,1).data.startsWith('iVBOR') && new TextDecoder().decode([65])==='A'").toBool()
            exit(ok ? 0:1)
        }
        readRequest()
    }
    func readRequest(){
        DispatchQueue.global().async {
            guard let line=readLine() else {exit(0)}
            DispatchQueue.main.async { self.js.objectForKeyedSubscript("request").call(withArguments:[line]) }
        }
    }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender:NSApplication)->Bool {true}
    func applicationWillTerminate(_ notification:Notification){if client != 0 {MIDIClientDispose(client)}}
}
if CommandLine.arguments.contains("--test"){
    func fakeBoot(_ pid:Int=2,_ product:String="OP-1 TE-BOOT",_ volume:String="TE-BOOT")->Bool{
        BootID(vid:0x2367,pid:pid,product:product,label:volume,model:"OP-1",kind:"msdos",removable:true,external:true,writable:true).eligible
    }
    precondition(fakeBoot() && !fakeBoot(0x102,"OP-1 field TE-BOOT") && !fakeBoot(2,"OP-1","OP-1") && !fakeBoot(2,"OP-1") && !fakeBoot(2,"OP-1 field TE-BOOT") && !fakeBoot(33,"OP-XY"))
    if CommandLine.arguments.contains("--backup-test"){
        let temp=FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try! FileManager.default.createDirectory(at:temp,withIntermediateDirectories:true)
        defer{try? FileManager.default.removeItem(at:temp)}
        setenv("QENNEL_HOME",temp.appendingPathComponent("Home").path,1)
        let lib=Library()
        let data=Data([1,2,3])
        try! data.write(to:temp.appendingPathComponent("fixture.knl"))
        let dir=lib.home.appendingPathComponent(try! lib.backupDirectory(temp))
        precondition((try! lib.restored(dir)).count==1)
        try! Data([4]).write(to:dir.appendingPathComponent("fixture.knl"))
        precondition((try? lib.restored(dir))==nil)
        print("Backup and damage detection OK")
    }
    let rx=Receiver()
    precondition(rx.parse([248,240,0,32,118,125,65]).isEmpty)
    precondition(rx.parse([248,1,2,247,240,1,247]) == [[240,0,32,118,125,65,1,2,247]])
    precondition(originalOP1(["Teenage Engineering OP-1 MIDI"]))
    precondition(originalOP1(["MIDI In", "OP‑1"]))
    precondition(originalOP1(["OP1 Port 1"]))
    precondition(!originalOP1(["OP-1 field MIDI"]))
    precondition(!originalOP1(["OP-10", "OP-XY"]))
    let a=Port(ref:1,entity:10,device:100,labels:["MIDI In","OP-1"])
    let b=Port(ref:2,entity:10,device:100,labels:["MIDI Out","OP-1"])
    let field=Port(ref:3,entity:20,device:200,labels:["OP-1 field"])
    let other=Port(ref:4,entity:30,device:300,labels:["OP-1 MIDI"])
    precondition(choosePair([a,field],[b,field])?.0.ref==1)
    precondition(choosePair([a],[other])==nil)
    precondition(choosePair([a,other],[b,other])==nil)
    precondition(choosePair([], [b])==nil)
    print("SysEx and MIDI detection OK");exit(0)
}
if server {
    let runner=App()
    runner.startServer()
    dispatchMain()
}
let app=NSApplication.shared
let delegate=App()
app.setActivationPolicy(server ? .prohibited : .regular);app.delegate=delegate;app.run()
