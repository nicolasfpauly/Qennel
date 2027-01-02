import JavaScriptCore
import ImageIO
import Cocoa
import WebKit
import CoreMIDI
import UniformTypeIdentifiers

func gifData(_ frames:[String],_ delays:[Double]) throws -> Data {
    let bad = NSError(domain:"qennel",code:1,userInfo:[NSLocalizedDescriptionKey:"could not encode gif."])
    let output=NSMutableData()
    guard (2...240).contains(frames.count),frames.count==delays.count,
          frames.reduce(0,{$0+$1.utf8.count})<=26000000,
          let dest=CGImageDestinationCreateWithData(output,"com.compuserve.gif" as CFString,frames.count,nil) else {throw bad}
    CGImageDestinationSetProperties(dest,[kCGImagePropertyGIFDictionary:[kCGImagePropertyGIFLoopCount:0]] as CFDictionary)
    var width=0
    for (frame,delay) in zip(frames,delays) {
        try autoreleasepool {
            guard let png=Data(base64Encoded:frame),png.starts(with:[137,80,78,71,13,10,26,10]),
                  let source=CGImageSourceCreateWithData(png as CFData,nil),
                  let image=CGImageSourceCreateImageAtIndex(source,0,nil),
                  [320,376,400].contains(image.width), image.width==image.height*2,
                  width==0 || width==image.width,delay.isFinite else{throw bad}
            width=image.width
            let duration=min(655.0,max(0.04,delay))
            CGImageDestinationAddImage(dest,image,[kCGImagePropertyGIFDictionary:[kCGImagePropertyGIFDelayTime:duration]] as CFDictionary)
        }
    }
    guard CGImageDestinationFinalize(dest) else {throw bad}
    return output as Data
}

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
        if ports.isEmpty { return "none" }
        return ports.map { $0.labels.isEmpty ? $0.title : $0.labels.joined(separator: " / ") }.joined(separator: "; ")
    }
    return "midi inputs · " + describe(sources) + "\nmidi outputs · " + describe(destinations)
}
let server = CommandLine.arguments.contains("--mcp")
final class HeaderDragArea:NSView {
    override var acceptsFirstResponder:Bool {false}
    override func mouseDown(with event:NSEvent){
        if event.clickCount==2 {window?.performZoom(nil)}
        else {window?.performDrag(with:event)}
    }
}
final class App:NSObject,NSApplicationDelegate,NSWindowDelegate,WKUIDelegate,WKScriptMessageHandlerWithReply,WKNavigationDelegate {
    let presetPlayer=PresetPlayer()
    let lib=Library()
    var armed:(String,Double)?
    var copying=false
    var buildProcess:Process?
    var win:NSWindow!
    var view:WKWebView!
    private let dig = DigHost()
    let fieldGuide=FieldGuide()
    let headerGap=HeaderDragArea(frame:.zero)
    // Launch Services can deliver documents before the web view exists.
    private var finderURLs = [URL]()
    private var pageReady = false
    private var deliveringFile = false
    func application(_ application:NSApplication, open urls:[URL]) {
        guard !server else { return }
        finderURLs.append(contentsOf:urls)
        win?.deminiaturize(nil)
        win?.makeKeyAndOrderFront(nil)
        application.activate(ignoringOtherApps:true)
        deliverNextFile()
    }
    func webView(_ webView:WKWebView, didFinish navigation:WKNavigation!) {
        pageReady = true
        deliverNextFile()
    }
    private func deliverNextFile() {
        guard pageReady, !deliveringFile, !finderURLs.isEmpty else {return}
        deliveringFile = true
        let url = finderURLs.removeFirst()
        DispatchQueue.global(qos:.userInitiated).async {
            let payload: String?
            let ext=url.pathExtension.lowercased()
            let limit=ext=="opmod" ? 8*1048576 : ext=="knl" ? 1048576 : 2*1048576
            if url.isFileURL && ["knl","opmod","aif","aiff","aifc"].contains(ext),
               let data=try? regular(url,limit), data.count<=limit {
                payload=data.base64EncodedString()
            } else { payload=nil }
            DispatchQueue.main.async {
                self.view.callAsyncJavaScript("return await queueFinderPlugin(filename, payload)",
                   arguments:["filename":url.lastPathComponent,"payload":payload ?? ""],
                   in:nil,in:.page) { result in
                    self.deliveringFile=false
                    if case .failure(let error)=result { NSApp.presentError(error) }
                    self.deliverNextFile()
                }
            }
        }
    }
    // Preserve AppKit controls, hover states and full-screen transitions.
    private func alignWindowButtons() {
        guard !win.styleMask.contains(.fullScreen) else {return}
        let buttons:[NSWindow.ButtonType]=[.closeButton,.miniaturizeButton,.zoomButton]
        for (index,kind) in buttons.enumerated() {
            guard let button=win.standardWindowButton(kind),let parent=button.superview else {continue}
            let center=parent.convert(NSPoint(x:23+23*CGFloat(index),y:win.frame.height-22),from:nil)
            let origin=NSPoint(x:center.x-button.frame.width/2,y:center.y-button.frame.height/2)
            if button.frame.origin != origin {button.setFrameOrigin(origin)}
        }
    }
    func windowDidResize(_ notification:Notification){alignWindowButtons();if let shell=win?.contentView {dig.layout(in:shell)}}
    func windowDidBecomeKey(_ notification:Notification){alignWindowButtons()}
    func windowDidExitFullScreen(_ notification:Notification){alignWindowButtons()}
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
            guard status==0 else { client=0; return bad("coremidi client unavailable (\(status)).",retry:true) }
        }
        if output==0 {
            let status=MIDIOutputPortCreate(client,"output" as CFString,&output)
            guard status==0 else { output=0;resetMIDI();return bad("coremidi output unavailable (\(status)).",retry:true) }
        }
        if input==0 {
            let status=MIDIInputPortCreateWithBlock(client,"input" as CFString,&input,{ [weak self] packets,_ in
                guard let self=self else{return}
                var bytes=[UInt8]()
                packets.unsafeSequence().forEach { packet in bytes.append(contentsOf:packet.bytes()) }
                if bytes.contains(175) {
                    let sample=bytes
                    DispatchQueue.main.async {
                        if server { self.js.objectForKeyedSubscript("receiveCapture").call(withArguments:[sample]) }
                        else { self.view.evaluateJavaScript("receiveCapture(\(sample))") }
                    }
                }
                for message in self.receiver.parse(bytes) {
                    DispatchQueue.main.async {if server {self.js.objectForKeyedSubscript("receiveMIDI").call(withArguments:[message]);return};self.view.evaluateJavaScript("receiveMIDI(\(message))")}
                }
            })
            guard status==0 else {input=0;resetMIDI();return bad("coremidi input unavailable (\(status)).",retry:true)}
        }
        let a=ports(true), b=ports(false)
        // Reconnect even when endpoint references are reused after a firmware restart.
        disconnect()
        guard let (source,destination)=choosePair(a,b) else {
            let found=a.contains(where:{$0.isOriginal}) || b.contains(where:{$0.isOriginal})
            let reason=found ? "ambiguous or missing ports. connect one original op-1." : "coremidi found no original op-1."
            return bad(reason+"\n"+midiDiagnostic(a,b),retry:!found || !a.contains(where:{$0.isOriginal}) || !b.contains(where:{$0.isOriginal}))
        }
        let status=MIDIPortConnectSource(input,source.ref,nil)
        guard status==0 else {resetMIDI();return bad("coremidi input refused (\(status)).\n"+midiDiagnostic(a,b),retry:true)}
        src=source.ref;dst=destination.ref
        return ["ok":true,"message":"MIDI : "+source.title+" ↔ "+destination.title]
    }
    func userContentController(_ controller:WKUserContentController,didReceive message:WKScriptMessage,replyHandler reply:@escaping (Any?,String?)->Void){
        guard message.frameInfo.isMainFrame else{return reply(nil,"access denied")}
        if message.name=="reader",let command=message.body as? String {
            fieldGuide.show(in:view,command:command)
            return reply(nil,nil)
        }
        if message.name=="headerGap" {
            guard let rect=message.body as? [Double],rect.count==3,
                  rect[0]>=0,rect[1]<=view.bounds.width,rect[2]>0,rect[2]<=80
            else {headerGap.frame = .zero;return reply(nil,nil)}
            let left=ceil(rect[0])
            headerGap.frame=NSRect(x:left,y:view.bounds.height-rect[2],
                                   width:max(0,floor(rect[1])-left),height:rect[2])
            return reply(nil,nil)
        }
        if !server, message.name=="midi",let req=message.body as? Obj,
           let sizes=req["audioLayout"] as? [Double],sizes.count==3,sizes.allSatisfy({(0...1).contains($0)}) {
            UserDefaults.standard.set(sizes,forKey:"audioLayout")
            return reply(true,nil)
        }
        if !server,message.name=="midi",let req=message.body as? Obj {
            if let value=req["pluginHistory"] as? String {
                let key="pluginHistoryV1"
                if value=="read" {return reply(UserDefaults.standard.string(forKey:key) ?? "",nil)}
                guard value.utf8.count<=2_000_000 else {return reply(nil,"inventory too large")}
                UserDefaults.standard.set(value,forKey:key)
                return reply(true,nil)
            }
            if let cmd=req["cloudAudio"] as? String {
                do {
                    if cmd=="newFolder" {
                        let group=req["synth"] as? Bool == true ? "synth":"drum"
                        guard let folder=req["folder"] as? String,DiskMedia.valid(folder,limit:24) else{throw Problem("check folder name")}
                        let dir=try DigHost.cloudFolder().appendingPathComponent(group+"/"+folder)
                        try fm.createDirectory(at:dir,withIntermediateDirectories:false)
                        return reply(true,nil)
                    }
                    if cmd=="saveKit" {
                        let root=try DigHost.cloudFolder()
                        let group=req["synth"] as? Bool == true ? "synth":"drum"
                        guard let folder=req["folder"] as? String,let name=req["name"] as? String,
                              [folder,name].allSatisfy({$0.range(of:"^[a-z0-9 _-]{1,24}$",options:.regularExpression) != nil && $0==$0.trimmingCharacters(in:.whitespacesAndNewlines)}),
                              let raw=req["bytes"] as? String,let data=Data(base64Encoded:raw),data.count<4000000,data.starts(with:Data("FORM".utf8)) else{throw Problem("check folder and preset name · 1–24 letters, numbers, spaces, - or _")}
                        let dir=root.appendingPathComponent(group+"/"+folder)
                        try fm.createDirectory(at:dir,withIntermediateDirectories:true)
                        try ensure(dir.resolvingSymlinksInPath().path==dir.path,"invalid folder")
                        let dest=dir.appendingPathComponent(name+".aif")
                        try ensure(!fm.fileExists(atPath:dest.path),"already saved · choose another name")
                        try data.write(to:dest,options:.withoutOverwriting)
                        try ensure(try Data(contentsOf:dest)==data,"save verification failed")
                        return reply(group+"/"+folder+"/"+name+".aif",nil)
                    }
                    if cmd=="saveSequence" {return reply(try DigHost.saveSequence(req["text"] as? String ?? ""),nil)};return reply(try DigHost.cloudAudio(cmd,req["path"] as? String),nil)}
                catch {return reply(nil,error.localizedDescription)}
            }
            if let action=req["dig"] as? String {
                if action=="chops" {
                    guard let web=view as? SampleWebView,web.editor != nil else {return reply(nil,"open dig first")}
                    let panel=NSOpenPanel()
                    panel.title="Choose a DIG chop"
                    panel.allowedContentTypes=[.wav]
                    panel.directoryURL=FileManager.default.urls(for:.documentDirectory,in:.userDomainMask).first?.appendingPathComponent("Dig/Chops",isDirectory:true)
                    panel.beginSheetModal(for:win){ result in
                        guard result == .OK,let url=panel.url else {return reply(false,nil)}
                        guard let data=SampleWebView.read(url) else {return reply(nil,"choose a valid wav under 64 mb")}
                        reply(["bytes":data.base64EncodedString(),"name":url.lastPathComponent],nil)
                    }
                    return
                }
                if action=="close" {(view as? SampleWebView)?.setEditor(nil);dig.close();return reply(true,nil)}
                guard let shell=win.contentView,let frame=req["frame"] as? [Double] else {return reply(nil,"missing dig layout")}
                if let r=req["editor"] as? [Double],r.count==4,r.allSatisfy({$0.isFinite && abs($0)<32768}) {
                    (view as? SampleWebView)?.setEditor(NSRect(x:r[0],y:r[1],width:r[2],height:r[3]))
                }
                (view as? SampleWebView)?.digsTarget=nil
                if let r=req["digs"] as? [Double],r.count==4,r.allSatisfy({$0.isFinite && abs($0)<32768}){
                    (view as? SampleWebView)?.digsTarget=NSRect(x:r[0],y:r[1],width:r[2],height:r[3])
                }
                let targets=req["libraryTargets"] as? [String:[Double]] ?? [:]
                (view as? SampleWebView)?.libraryTargets=targets.compactMapValues { r -> NSRect? in
                    guard r.count==4,r.allSatisfy({$0.isFinite && abs($0)<32768}),r[2]>0,r[3]>0 else{return nil}
                    return NSRect(x:r[0],y:r[1],width:r[2],height:r[3])
                }
                dig.position(frame,in:shell)
                if action=="layout" {return reply(true,nil)}
                guard action=="open" else {return reply(nil,"unknown dig action")}
                return dig.open(in:shell,completion:reply)
            }
            if let names=req["releaseCheck"] as? [String]{
                Task { @MainActor in reply(await Companion.releases(names),nil) };return
            }
            if let op=req["companion"] as? String{
                do{
                    let prefs=UserDefaults.standard
                    if op=="inbox"{return reply(try Companion.inbox(req["id"] as? String ?? ""),nil)}
                    if op=="profiles"{
                        let key=req["demo"] as? Bool==true ? "demoProfiles":"pluginProfiles"
                        if let text=req["value"] as? String{
                            try ensure(text.utf8.count<500000,"profile limit reached")
                            prefs.set(text,forKey:key)
                        }
                        return reply(["value":prefs.string(forKey:key) ?? "[]"],nil)
                    }
                    let paths=prefs.stringArray(forKey:"localCompiler") ?? []
                    if op=="authorise"{
                        if req["allow"] as? Bool==true{prefs.set(try Companion.approved(paths),forKey:"approvedCompiler")}
                        else{prefs.removeObject(forKey:"approvedCompiler")}
                    }
                    let approved=prefs.string(forKey:"approvedCompiler")
                    return reply(approved != nil && approved == (try? Companion.approved(paths)),nil)
                }catch{return reply(nil,error.localizedDescription)}
            }
            if let cmd=req["sampleStudio"] as? String {return SampleStudio.shared.handle(cmd,req,win,reply)}
            if let op=req["studio"] as? String {return Studio.handle(op,req,reply)}
            if let text=req["catalogue"] as? String {
                let key="audioCatalogue"
                if text=="read"{return reply(["value":UserDefaults.standard.string(forKey:key) ?? "{}"],nil)}
                guard text.utf8.count<2000000,(try? JSONSerialization.jsonObject(with:Data(text.utf8))) is Obj else{return reply(nil,"invalid catalogue")}
                UserDefaults.standard.set(text,forKey:key)
                return reply(true,nil)
            }
        }
        if !server, message.name=="midi",let req=message.body as? Obj,req["diskMedia"] != nil {
            if req["diskMedia"] as? String == "drag" {
                do{try AudioDrag.shared.begin(req,view);reply(true,nil)}catch{reply(nil,error.localizedDescription)}
                return
            }
            if req["cloud"] as? Bool==true {
                do {
                    let folder=["saveDig","scan","sequenceCloud","autoFiles","restoreMissing","moveSound","saveParameters","exportPresets"].contains(req["diskMedia"] as? String ?? "") ? try DigHost.cloudFolder():nil
                    DiskMedia.cloud.handle(req,cloudRoot:folder,reply)
                } catch {reply(nil,error.localizedDescription)}
                return
            }
            DiskMedia.shared.handle(req,reply)
            return
        }
        send(message.body,reply:reply)
    }
    func send(_ body:Any,reply:@escaping (Any?,String?)->Void){
        if server,let req=body as? Obj,let op=req["op"] as? String{
            do{
                if ["compile_local_plugin","store_audio_kit"].contains(op){return reply(try Companion.service(op,req),nil)}
                if ["prepare_audio_samples","audit_audio_clips","export_audio_stems"].contains(op){return reply(try DiskMedia().sessionTool(op,req),nil)}
            }catch{return reply(nil,error.localizedDescription)}
        }
        if server,let req=body as? Obj,let op=req["op"] as? String,op.contains("_audio") {
            do{return reply(try DiskMedia().mcpMedia(op,req["id"] as? String ?? ""),nil)}catch{return reply(nil,error.localizedDescription)}
        }
        if let req=body as? Obj,req["op"] != nil{
            do{return reply(try dev(req),nil)}catch{return reply(nil,error.localizedDescription)}
        }
        if !server,body as? String == "gestureMap" {
            return reply(UserDefaults.standard.array(forKey:"gestureMapV2") ?? [],nil)
        }
        if !server,let req=body as? Obj,let map=req["gestureMap"] as? [Int],
           map.count==20,map.allSatisfy({ (0...13).contains($0) }) {
            UserDefaults.standard.set(map,forKey:"gestureMapV2")
            return reply(true,nil)
        }
        if !server, let req=body as? Obj, let names=req["ignoredUpdates"] as? [String] {
            guard names.count <= 4096, names.allSatisfy({ !$0.isEmpty && $0.utf8.count <= 64 }) else {
                return reply(nil,"invalid ignored plugin list")
            }
            UserDefaults.standard.set(names,forKey:"ignoredUpdates")
            return reply(true,nil)
        }
        if !server,let req=body as? Obj,let mode=req["oplugView"] as? String,["cards","list"].contains(mode) {
            UserDefaults.standard.set(mode,forKey:"oplugView")
            return reply(true,nil)
        }
        if !server,let req=body as? Obj,let key=req["oplug"] as? String {
            Task { @MainActor in
                do {reply(try await OplugStore.shared.fetch(key),nil)}
                catch {reply(nil,error.localizedDescription)}
            }
            return
        }
        if !server,let req=body as? Obj,let mods=req["opmods"] as? [[String:String]] {
            return reviewOpus(mods,reply:reply)
        }
        if !server, body as? String == "stopAudition" {
            presetPlayer.stop()
            return reply(true,nil)
        }
        if !server, let req=body as? Obj,req["audition"] != nil {
            return presetPlayer.play(req,reply:reply)
        }
        if !server, let req=body as? Obj,let sounds=req["generatedSounds"] as? String {
            guard sounds.utf8.count<3000000,
                  (try? JSONSerialization.jsonObject(with:Data(sounds.utf8))) is [Obj] else{return reply(nil,"invalid preset library")}
            UserDefaults.standard.set(sounds,forKey:"generatedSounds")
            return reply(true,nil)
        }
        if !server, let scopes=(body as? Obj)?["presetScopes"] as? [String], scopes.count==2,
           ["","installed","absent"].contains(scopes[0]),["","present","missing"].contains(scopes[1]){
            UserDefaults.standard.set(scopes,forKey:"presetScopes")
            return reply(true,nil)
        }
        if !server, body as? String == "workshopVersion" {
            let request=URLRequest(url:workshopURL,timeoutInterval:8)
            URLSession(configuration:.ephemeral).dataTask(with:request){data,response,_ in
                var version=""
                if let data=data,data.count<2000000,response?.url?.host==workshopURL.host,
                   (response as? HTTPURLResponse)?.statusCode==200,
                   let page=String(data:data,encoding:.utf8)?.lowercased(),
                   let title=page.range(of:#"<title>[^<]*hundekraft [0-9]+\.[0-9]+ beta [0-9]+"#,options:.regularExpression){
                    version=String(page[title]).components(separatedBy:"hundekraft ").last ?? ""
                }
                let result=version
                DispatchQueue.main.async{reply(result,nil)}
            }.resume()
            return
        }
        if !server, body as? String == "pickPresets" {
            let panel=NSOpenPanel()
            panel.title="import op-1 presets"
            panel.allowsMultipleSelection=true
            panel.allowedContentTypes=["aif","aiff","aifc"].compactMap { UTType(filenameExtension:$0) }
            panel.beginSheetModal(for:win){ result in
                guard result == .OK else { return reply(false,nil) }
                guard panel.urls.count<=128 else { return reply(nil,"select up to 128 presets.") }
                self.finderURLs.append(contentsOf:panel.urls)
                reply(true,nil)
                self.deliverNextFile()
            }
            return
        }
        if !server, body as? String == "presetBank" {
            guard let url=Bundle.main.url(forResource:"presets",withExtension:"json"),
                  let text=try? String(contentsOf:url,encoding:.utf8) else{return reply(nil,"missing catalogue")}
            return reply([text,UserDefaults.standard.stringArray(forKey:"presetStars") ?? [],UserDefaults.standard.string(forKey:"generatedSounds") ?? "[]",UserDefaults.standard.stringArray(forKey:"presetScopes") ?? ["",""]] as [Any],nil)
        }
        if !server, let req=body as? Obj,let stars=req["presetStars"] as? [String],stars.count<=10000 {
            UserDefaults.standard.set(stars,forKey:"presetStars")
            return reply(true,nil)
        }
        if !server, let req=body as? [String:String],let encoded=req["aif"],
           let data=Data(base64Encoded:encoded),data.starts(with:"FORM".utf8),
           data.dropFirst(8).starts(with:"AIFC".utf8) {
            let panel=NSSavePanel()
            panel.allowedContentTypes=[UTType(filenameExtension:"aif")!]
            let name=(req["name"] ?? "preset").replacingOccurrences(of:"/",with:"-")
            panel.nameFieldStringValue=name+".aif"
            panel.beginSheetModal(for:win){ r in
                guard r == .OK,let url=panel.url else{return reply(false,nil)}
                do{try data.write(to:url,options:.atomic);reply(true,nil)}
                catch{reply(nil,error.localizedDescription)}
            }
            return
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
        if !server,body as? String=="bundledCapture" {
            guard let url=Bundle.main.url(forResource:"capture",withExtension:"knl"),
                  let bytes=try? Data(contentsOf:url) else{return reply(nil,"capture.knl missing.")}
            return reply(bytes.base64EncodedString(),nil)
        }
        if !server,let req=body as? Obj,let frames=req["gif"] as? [String],let delays=req["delays"] as? [Double] {
            let panel=NSSavePanel()
            panel.allowedContentTypes=[.gif]
            panel.nameFieldStringValue="op-1-\(Int(Date().timeIntervalSince1970)).gif"
            panel.beginSheetModal(for:win){ r in
                guard r == .OK,let url=panel.url else{return reply(false,nil)}
                DispatchQueue.global(qos:.userInitiated).async {
                    do {
                        try gifData(frames,delays).write(to:url,options:.atomic)
                        DispatchQueue.main.async{reply(true,nil)}
                    } catch { DispatchQueue.main.async{reply(nil,error.localizedDescription)} }
                }
            }
            return
        }
        let raw:[Int]
        if let req=body as? Obj,let block=req["capture"] as? Int, dst != 0, (0..<14000).contains(block) || block==16378 || block==16379 || block==16381 || block==16382 {
            raw=[174,127,124,174,block>>7,block&127]
        } else {
        guard let packet=body as? [Int], (9...96).contains(packet.count),packet.starts(with:[240,0,32,118,125]),(server ? [1,7,8,15,19].contains(packet[5]) : ((1...11).contains(packet[5]) || [13,14,15,19].contains(packet[5]))),packet.last==247,packet.dropFirst().dropLast().allSatisfy({(0...127).contains($0)}),dst != 0 else{return reply(nil,"op-1 disconnected or invalid message.")}
            raw=packet
        }
        var list=MIDIPacketList()
        let status:OSStatus=withUnsafeMutablePointer(to:&list){ ptr in
            let start=MIDIPacketListInit(ptr)
            _ = MIDIPacketListAdd(ptr,MemoryLayout<MIDIPacketList>.size,start,0,raw.count,raw.map{UInt8($0)})
            return MIDISend(output,dst,ptr)
        }
        reply(status==0,status==0 ? nil:"coremidi send failed (\(status)).")
    }
    func webView(_ webView:WKWebView,runOpenPanelWith parameters:WKOpenPanelParameters,initiatedByFrame frame:WKFrameInfo,completionHandler:@escaping ([URL]?)->Void){
        let p=NSOpenPanel()
        p.allowsMultipleSelection = parameters.allowsMultipleSelection
        webView.evaluateJavaScript("document.querySelector('#sampleStudio[open]') ? 'sample' : !document.getElementById('audio').hidden"){value,_ in
            p.allowedContentTypes=(value as? String == "sample" ? ["wav","mp3","aiff","aif","aifc"] : value as? Bool == true ? ["wav","aif","aiff"]:["knl","opmod"]).compactMap { UTType(filenameExtension:$0) }
            p.beginSheetModal(for:self.win){r in completionHandler(r == .OK ? p.urls:nil)}
        }
    }
    func webView(_ webView:WKWebView,decidePolicyFor action:WKNavigationAction,decisionHandler:@escaping(WKNavigationActionPolicy)->Void){
        if action.navigationType == .linkActivated,let url=action.request.url {
            let repos=["clipeditor","expression","keyvel","transfer","library","qatsi"]
            if Companion.repos.values.contains(where:{url.absoluteString=="https://github.com/nicolasfpauly/"+$0+"/releases/latest"}) ||
                url.absoluteString=="https://oplug1.dev/" ||
                url.absoluteString=="https://op1.fun/" ||
                url.absoluteString.range(of:"^https://oplug1[.]dev/[a-zA-Z0-9_-]+/[a-zA-Z0-9_-]+/$",options:.regularExpression) != nil ||
                url.absoluteString.hasPrefix("https://hundekraft.github.io/op1-workshop/beta/manual.html#") ||
                repos.contains(where:{url.absoluteString=="https://github.com/nicolasfpauly/"+$0 || url.absoluteString=="https://github.com/nicolasfpauly/"+$0+"#readme"}) ||
                url.absoluteString=="https://hk-original-guide-nfp-34.nicolasfpauly.chatgpt.site/#ref-qatsi" ||
                url.absoluteString=="https://hk-original-guide-nfp-34.nicolasfpauly.chatgpt.site/#ref-presets-install" {
                NSWorkspace.shared.open(url)
            }
        }
        decisionHandler(action.request.url?.absoluteString == "about:blank" ? .allow:.cancel)
    }
    private let appearanceMenu = NSMenu(title:"appearance")
    @objc private func chooseAppearance(_ item:NSMenuItem) {
        UserDefaults.standard.set(item.title,forKey:"qennelAppearance")
        applyAppearance()
    }
    private func applyAppearance() {
        let mode = UserDefaults.standard.string(forKey:"qennelAppearance") ?? "system"
        switch mode {
        case "dark": NSApp.appearance = NSAppearance(named:.darkAqua)
        case "light": NSApp.appearance = NSAppearance(named:.aqua)
        default: NSApp.appearance = nil
        }
        for item in appearanceMenu.items { item.state = item.title == mode ? .on : .off }
    }
    func applicationDidFinishLaunching(_ notification:Notification){
        let menu=NSMenu()
        for (name,items) in [("Qennel",[("quit qennel","terminate:","q"),("close","performClose:","w")]),("edit",[("cut","cut:","x"),("copy","copy:","c"),("paste","paste:","v"),("select all","selectAll:","a")])]{
            let sub=NSMenu(title:name)
            menu.addItem(withTitle:name,action:nil,keyEquivalent:"").submenu=sub
            for (label,action,key) in items {sub.addItem(withTitle:label,action:NSSelectorFromString(action),keyEquivalent:key)}
        }
        let settings=NSMenu(title:"settings")
        settings.addItem(withTitle:"appearance",action:nil,keyEquivalent:"").submenu=appearanceMenu
        for choice in ["system","light","dark"] {
            appearanceMenu.addItem(withTitle:choice,action:#selector(chooseAppearance(_:)),keyEquivalent:"").target=self
        }
        if let appMenu=menu.items.first?.submenu {
            appMenu.insertItem(withTitle:"settings",action:nil,keyEquivalent:"",at:0).submenu=settings
            appMenu.insertItem(.separator(),at:1)
        }
        NSApp.mainMenu=menu
        applyAppearance()
        let cfg=WKWebViewConfiguration()
        cfg.websiteDataStore = .nonPersistent()
        cfg.userContentController.addScriptMessageHandler(self,contentWorld:.page,name:"midi")
        // Keep the native drag target between the actual controls at every breakpoint.
        cfg.userContentController.addScriptMessageHandler(self,contentWorld:.page,name:"headerGap")
        cfg.userContentController.addScriptMessageHandler(self,contentWorld:.page,name:"reader")
        cfg.userContentController.addUserScript(WKUserScript(source:"""
        (() => {
          const header = document.querySelector('header')
          const nav = header.querySelector('nav')
          const connection = header.querySelector('.connection')
          const observer = new ResizeObserver(() => {
            window.webkit.messageHandlers.headerGap.postMessage([
              nav.getBoundingClientRect().right, connection.getBoundingClientRect().left,
              header.getBoundingClientRect().bottom
            ])
          })
          for (const item of [header, nav, connection]) observer.observe(item)
        })()
        """,injectionTime:.atDocumentEnd,forMainFrameOnly:true))
        let web=SampleWebView(frame:.zero,configuration:cfg)
        web.enableDrops()
        view=web
        view.uiDelegate=self;view.navigationDelegate=self
        win=NSWindow(contentRect:NSRect(x:0,y:0,width:min(1440,(NSScreen.main?.visibleFrame.width ?? 1440)),height:min(950,(NSScreen.main?.visibleFrame.height ?? 950)-32)),styleMask:[.titled,.closable,.miniaturizable,.resizable,.fullSizeContentView],backing:.buffered,defer:false)
        win.delegate=self
        win.title="qennel"
        win.titleVisibility = .hidden
        win.titlebarAppearsTransparent = true
        win.titlebarSeparatorStyle = .none
        win.backgroundColor = NSColor(name:nil) { appearance in
            appearance.bestMatch(from:[.darkAqua,.aqua]) == .darkAqua
                ? NSColor(srgbRed:32/255,green:34/255,blue:36/255,alpha:1)
                : NSColor(srgbRed:224/255,green:225/255,blue:226/255,alpha:1)
        }
        let shell=NSView(frame:win.contentView!.bounds)
        win.contentView=shell
        view.frame=shell.bounds
        view.autoresizingMask=[.width,.height]
        shell.addSubview(view)
        AudioDrag.shared.watch(view)
        let drag=HeaderDragArea(frame:NSRect(x:0,y:shell.bounds.height-55,width:198,height:55))
        drag.autoresizingMask=[.minYMargin,.maxXMargin]
        shell.addSubview(drag)
        headerGap.autoresizingMask=[.minYMargin,.maxXMargin]
        shell.addSubview(headerGap)
        win.minSize=NSSize(width:790,height:550);win.center()
        let html=try! String(contentsOf:Bundle.main.url(forResource:"Qennel",withExtension:"html")!,encoding:.utf8)
        var css=""
        for (file,family,weight) in [("Inter-Regular","inter",400),("Inter-Medium","inter",500),("Inter-SemiBold","inter",600),("IBMPlexMono-Regular","plex",400)]{
            if let url=Bundle.main.url(forResource:file,withExtension:"ttf",subdirectory:"fonts"),let data=try? Data(contentsOf:url){
                css += "@font-face{font-family:\(family);font-weight:\(weight);src:url(data:font/ttf;base64,\(data.base64EncodedString()))}"
            }
        }
        let resources=Bundle.main.resourceURL!
        let faces=try! String(contentsOf:resources.appendingPathComponent("field-guide.css"),encoding:.utf8)
        let guide=try! String(contentsOf:resources.appendingPathComponent("guide-ui.css"),encoding:.utf8)
        let hardware=try! Data(contentsOf:resources.appendingPathComponent("op-1.svg"))
        let layout=UserDefaults.standard.array(forKey:"audioLayout") as? [Double] ?? []
        let media=try! String(contentsOf:resources.appendingPathComponent("media.js"),encoding:.utf8)
            .replacingOccurrences(of:"/*audio-layout*/",with:layout.map{String($0)}.joined(separator:","))
        let sample=try! String(contentsOf:resources.appendingPathComponent("sample.js"),encoding:.utf8)
        let ignored=UserDefaults.standard.stringArray(forKey:"ignoredUpdates") ?? []
        let extra=try! String(contentsOf:resources.appendingPathComponent("intelligence.js"),encoding:.utf8)
            .replacingOccurrences(of:"/*ignored-updates*/",with:JSONEncoder().encode(ignored).base64EncodedString())
        let projects=try! String(contentsOf:resources.appendingPathComponent("projects.js"),encoding:.utf8)
        let artwork=":root{--op1-art:url(data:image/svg+xml;base64,\(hardware.base64EncodedString()))}"
        view.loadHTMLString(html.replacingOccurrences(of:"/*fonts*/",with:css+faces)
            .replacingOccurrences(of:"/*disk-media*/",with:sample+"\n"+media+"\n"+extra+"\n"+projects)
            .replacingOccurrences(of:"__OPLUG_VIEW__",with:UserDefaults.standard.string(forKey:"oplugView") == "list" ? "list" : "cards")
            .replacingOccurrences(of:"/*guide-ui*/",with:artwork+guide),baseURL:nil)
        if server {return}
        if ["waiting","copying","ejecting"].contains(lib.status["phase"] as? String ?? "") {try? lib.record("interrupted",lib.status["id"] as? String ?? "")}
        Timer.scheduledTimer(withTimeInterval:1,repeats:true){[weak self] _ in self?.monitor()}
        for kind in [NSWindow.ButtonType.closeButton,.miniaturizeButton,.zoomButton] {
            guard let button=win.standardWindowButton(kind) else {continue}
            button.postsFrameChangedNotifications=true
            NotificationCenter.default.addObserver(forName:NSView.frameDidChangeNotification,object:button,queue:.main) { [weak self] _ in
                DispatchQueue.main.async {self?.alignWindowButtons()}
            }
        }
        win.makeKeyAndOrderFront(nil);NSApp.activate(ignoringOtherApps:true)
        DispatchQueue.main.async {self.win.layoutIfNeeded();self.alignWindowButtons()}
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
        bind("bytes64",{(raw:[UInt8])->String in Data(raw).base64EncodedString()} as @convention(block) ([UInt8])->String)
        bind("from64",{(raw:String)->[UInt8] in Array(Data(base64Encoded:raw) ?? Data())} as @convention(block) (String)->[UInt8])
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
        js.evaluateScript(try! String(contentsOf:Bundle.main.url(forResource:"sample",withExtension:"js")!,encoding:.utf8))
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
    func applicationWillTerminate(_ notification:Notification){dig.close();if client != 0 {MIDIClientDispose(client)}}
}
if CommandLine.arguments.contains("--test"){
    try! DiskMedia.fixtureTest()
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
