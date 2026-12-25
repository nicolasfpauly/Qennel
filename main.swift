import Cocoa
import WebKit
import CoreMIDI
import UniformTypeIdentifiers

final class Receiver {
    var capturing = false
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
final class App:NSObject,NSApplicationDelegate,WKUIDelegate,WKScriptMessageHandlerWithReply,WKNavigationDelegate {
    var win:NSWindow!
    var view:WKWebView!
    var client:MIDIClientRef=0, input:MIDIPortRef=0, output:MIDIPortRef=0
    var src:MIDIEndpointRef=0,dst:MIDIEndpointRef=0
    let receiver = Receiver()
    func disconnect() {
        if src != 0 && input != 0 { MIDIPortDisconnectSource(input,src) }
        src=0;dst=0
        receiver.lock.lock(); receiver.buffer.removeAll(); receiver.capturing=false; receiver.lock.unlock()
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
                        self.view.evaluateJavaScript("lostDevice()")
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
                self.receiver.lock.lock()
                let capturing = self.receiver.capturing
                self.receiver.lock.unlock()
                if capturing {
                    let incoming = bytes
                    DispatchQueue.main.async { self.view.evaluateJavaScript("receiveCapture(\(incoming))") }
                }
                for message in self.receiver.parse(bytes) {
                    DispatchQueue.main.async {self.view.evaluateJavaScript("receiveMIDI(\(message))")}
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
        if message.body as? String == "connect" {return reply(connect(),nil)}
        if let body = message.body as? [String:Any], let command = body["capture"] as? Int,
           (0..<14000).contains(command) || command == 16382 || command == 16381 {
            receiver.lock.lock()
            receiver.capturing = command != 16381 && dst != 0
            receiver.lock.unlock()
            guard dst != 0 else { return reply(nil,"OP-1 déconnecté.") }
            var list = MIDIPacketList()
            let result:OSStatus = withUnsafeMutablePointer(to:&list) { ptr in
                var packet = MIDIPacketListInit(ptr)
                for v in [16380,command] {
                    let bytes:[UInt8] = [0xae,UInt8(v >> 7),UInt8(v & 127)]
                    guard let p = MIDIPacketListAdd(ptr,MemoryLayout<MIDIPacketList>.size,packet,0,3,bytes) else { return -1 }
                    packet = p
                }
                return MIDISend(output,dst,ptr)
            }
            return reply(result == 0,result == 0 ? nil : "Envoi MIDI impossible.")
        }
        if let body = message.body as? [String:Any], let png = body["png"] as? String,
           png.count < 600000, let data = Data(base64Encoded:png),
           data.starts(with:[137,80,78,71,13,10,26,10]) {
            let panel = NSSavePanel()
            panel.allowedContentTypes = [.png]
            let stamp = DateFormatter()
            stamp.dateFormat = "yyyyMMdd-HHmmss"
            panel.nameFieldStringValue = "OP-1-" + stamp.string(from:Date()) + ".png"
            panel.beginSheetModal(for:win) { result in
                guard result == .OK, let url = panel.url else { return reply(false,nil) }
                do { try data.write(to:url,options:.atomic); reply(true,nil) }
                catch { reply(nil,error.localizedDescription) }
            }
            return
        }
        guard let raw=message.body as? [Int], (9...96).contains(raw.count),raw.starts(with:[240,0,32,118,125]),(1...11).contains(raw[5]),raw.last==247,raw.dropFirst().dropLast().allSatisfy({(0...127).contains($0)}),dst != 0 else{return reply(nil,"OP-1 déconnecté ou message invalide.")}
        var list=MIDIPacketList()
        let status:OSStatus=withUnsafeMutablePointer(to:&list){ ptr in
            let start=MIDIPacketListInit(ptr)
            guard MIDIPacketListAdd(ptr,MemoryLayout<MIDIPacketList>.size,start,0,raw.count,raw.map{UInt8($0)}) != nil else { return -1 }
            return MIDISend(output,dst,ptr)
        }
        reply(status==0,status==0 ? nil:"Échec de l’envoi CoreMIDI (\(status)).")
    }
    func webView(_ webView:WKWebView,runOpenPanelWith parameters:WKOpenPanelParameters,initiatedByFrame frame:WKFrameInfo,completionHandler:@escaping ([URL]?)->Void){
        let p=NSOpenPanel()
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
        win.makeKeyAndOrderFront(nil);NSApp.activate(ignoringOtherApps:true)
    }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender:NSApplication)->Bool {true}
    func applicationWillTerminate(_ notification:Notification){if client != 0 {MIDIClientDispose(client)}}
}
if CommandLine.arguments.contains("--test"){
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
let app=NSApplication.shared
let delegate=App()
app.setActivationPolicy(.regular);app.delegate=delegate;app.run()
