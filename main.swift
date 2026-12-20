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
func matching(_ source:Bool)->[MIDIEndpointRef] {
    var result=[MIDIEndpointRef]()
    for i in 0..<(source ? MIDIGetNumberOfSources():MIDIGetNumberOfDestinations()){
        let p=source ? MIDIGetSource(i):MIDIGetDestination(i)
        var offline:Int32=0
        MIDIObjectGetIntegerProperty(p,kMIDIPropertyOffline,&offline)
        if offline != 0 {continue}
        for key in [kMIDIPropertyName,kMIDIPropertyDisplayName] {
            var str:Unmanaged<CFString>?
            if MIDIObjectGetStringProperty(p,key,&str)==0,let s=str?.takeRetainedValue(), s as String == "OP-1" {
                result.append(p);break
            }
        }
    }
    return result
}
final class App:NSObject,NSApplicationDelegate,WKUIDelegate,WKScriptMessageHandlerWithReply,WKNavigationDelegate {
    var win:NSWindow!
    var view:WKWebView!
    var client:MIDIClientRef=0, input:MIDIPortRef=0, output:MIDIPortRef=0
    var src:MIDIEndpointRef=0,dst:MIDIEndpointRef=0
    func connect()->Bool {
        if client==0 {
            guard MIDIClientCreateWithBlock("Qennel" as CFString,&client,{ [weak self] _ in
                DispatchQueue.main.async {
                    guard let self=self,self.src != 0 else{return}
                    if matching(true) != [self.src] || matching(false) != [self.dst] {
                        MIDIPortDisconnectSource(self.input,self.src)
                        self.src=0;self.dst=0
                        self.view.evaluateJavaScript("lostDevice()")
                    }
                }
            })==0 else{return false}
        }
        if output==0 && MIDIOutputPortCreate(client,"Sortie" as CFString,&output) != 0 {return false}
        if input==0 {
            let receiver=Receiver()
            guard MIDIInputPortCreateWithBlock(client,"Entrée" as CFString,&input,{ [weak self] packets,_ in
                var bytes=[UInt8]()
                packets.unsafeSequence().forEach { packet in
                    bytes.append(contentsOf:packet.bytes())
                }
                for message in receiver.parse(bytes) {
                    DispatchQueue.main.async {self?.view.evaluateJavaScript("receiveMIDI(\(message))")}
                }
            })==0 else{return false}
        }
        let a=matching(true),b=matching(false)
        guard a.count==1,b.count==1 else{return false}
        if src != a[0] {
            if src != 0 {MIDIPortDisconnectSource(input,src);src=0}
            guard MIDIPortConnectSource(input,a[0],nil)==0 else{return false}
            src=a[0]
        }
        dst=b[0];return true
    }
    func userContentController(_ controller:WKUserContentController,didReceive message:WKScriptMessage,replyHandler reply:@escaping (Any?,String?)->Void){
        guard message.frameInfo.isMainFrame else{return reply(nil,"Accès refusé")}
        if message.body as? String == "connect" {return reply(connect(),nil)}
        guard let raw=message.body as? [Int], (9...96).contains(raw.count),raw.starts(with:[240,0,32,118,125]),(1...11).contains(raw[5]),raw.last==247,raw.dropFirst().dropLast().allSatisfy({(0...127).contains($0)}),dst != 0 else{return reply(nil,"OP-1 déconnecté ou message invalide.")}
        var list=MIDIPacketList()
        let status:OSStatus=withUnsafeMutablePointer(to:&list){ ptr in
            let start=MIDIPacketListInit(ptr)
            _ = MIDIPacketListAdd(ptr,MemoryLayout<MIDIPacketList>.size,start,0,raw.count,raw.map{UInt8($0)})
            return MIDISend(output,dst,ptr)
        }
        reply(status==0,status==0 ? nil:"Échec de l’envoi CoreMIDI.")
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
    print("SysEx OK");exit(0)
}
let app=NSApplication.shared
let delegate=App()
app.setActivationPolicy(.regular);app.delegate=delegate;app.run()
