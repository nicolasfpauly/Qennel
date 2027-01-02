import Cocoa
import AVFoundation
import CoreAudioKit

/// Loads the installed instrument only while the sample editor requests it.
@MainActor final class DigHost {
    private var engine: AVAudioEngine?
    private var editor: NSViewController?
    private var panel: NSScrollView?
    private var reply: ((Any?,String?)->Void)?
    private var generation = 0
    private var size = NSSize.zero
    private static let component = AudioComponentDescription(componentType:kAudioUnitType_MusicDevice,
        componentSubType:0x5a646967, componentManufacturer:0x526d7a64, componentFlags:0, componentFlagsMask:0) // Zdig Rmzd

    // The shared library lives directly in iCloud Drive/Qennel.
    static func cloudFolder() throws -> URL {
        let fm=FileManager.default
        let root=fm.homeDirectoryForCurrentUser.appendingPathComponent("Library/Mobile Documents/com~apple~CloudDocs",isDirectory:true)
        guard (try? root.resourceValues(forKeys:[.isDirectoryKey]).isDirectory)==true else {throw CocoaError(.fileNoSuchFile)}
        let folder=root.appendingPathComponent("Qennel",isDirectory:true)
        if !fm.fileExists(atPath:folder.path) {try fm.createDirectory(at:folder,withIntermediateDirectories:false)}
        guard try folder.resourceValues(forKeys:[.isSymbolicLinkKey]).isSymbolicLink==false else {throw CocoaError(.fileWriteNoPermission)}
        let ws=NSWorkspace.shared
        let icon=ws.icon(forFile:folder.path)
        if !fm.fileExists(atPath:folder.appendingPathComponent("Icon\r").path) {
            let size=NSSize(width:512,height:512)
            let image=NSImage(size:size)
            image.lockFocus()
            icon.draw(in:NSRect(origin:.zero,size:size))
            NSApp.applicationIconImage.draw(in:NSRect(x:116,y:70,width:280,height:280))
            image.unlockFocus()
            ws.setIcon(image,forFile:folder.path,options:[])
        }
        // Same spelling as the original OP-1 and Hundekraft disk export.
        for sub in ["synth","drum","fx","lfo","seq","seq/synth","seq/drum","seq/synth/finger","seq/synth/endless","seq/drum/finger","seq/drum/endless"] {
            let target=folder.appendingPathComponent(sub,isDirectory:true)
            if !fm.fileExists(atPath:target.path){try fm.createDirectory(at:target,withIntermediateDirectories:false)}
            let meta=try target.resourceValues(forKeys:[.isSymbolicLinkKey,.isDirectoryKey])
            guard meta.isSymbolicLink==false,meta.isDirectory==true else {throw CocoaError(.fileWriteNoPermission)}
        }
        return folder
    }

    static func saveSequence(_ text:String)throws -> String {
        let data=Data(text.utf8)
        guard data.count<32768,let obj=try JSONSerialization.jsonObject(with:data) as? [String:Any],
              let kind=obj["kind"] as? String,["seq-synth","seq-drum"].contains(kind),
              let type=obj["type"] as? String,["endless","finger"].contains(type),
              let name=obj["name"] as? String,name.range(of:"^[a-z0-9 _-]{1,32}$",options:.regularExpression) != nil,
              name==name.trimmingCharacters(in:.whitespacesAndNewlines),
              let pat=obj["pattern"] as? String,(4...6144).contains(pat.utf8.count),
              pat.hasPrefix(type=="endless" ? "E1;":"F1;"),
              pat.utf8.allSatisfy({ "0123456789ABCDEFx:.,/;-".utf8.contains($0) }) else{throw Problem("check name, kind, type and pattern")}
        let relative="seq/"+String(kind.dropFirst(4))+"/"+type
        let folder=try cloudFolder().appendingPathComponent(relative)
        if !FileManager.default.fileExists(atPath:folder.path){try FileManager.default.createDirectory(at:folder,withIntermediateDirectories:false)}
        guard try folder.resourceValues(forKeys:[.isSymbolicLinkKey]).isSymbolicLink==false else{throw Problem("invalid folder")}
        let file=folder.appendingPathComponent(name+".json")
        try ensure(!FileManager.default.fileExists(atPath:file.path),"name already taken · choose another name")
        try JSONSerialization.data(withJSONObject:obj,options:[.withoutEscapingSlashes,.sortedKeys]).write(to:file,options:.withoutOverwriting)
        return relative+"/"+name+".json"
    }

    static func cloudAudio(_ command:String,_ path:String?) throws -> Any {
        let fm=FileManager.default
        let root=try cloudFolder()
        if command=="folder" {return NSWorkspace.shared.open(root)}
        if command=="list" {
            let keys:Set<URLResourceKey>=[.isDirectoryKey,.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey,.contentModificationDateKey]
            guard let files=fm.enumerator(at:root,includingPropertiesForKeys:Array(keys),options:[.skipsHiddenFiles,.skipsPackageDescendants]) else {throw CocoaError(.fileReadNoPermission)}
            var rows=[[String:Any]]()
            for case let url as URL in files {
                guard let meta=try? url.resourceValues(forKeys:keys),meta.isSymbolicLink==false else {continue}
                let parts=String(url.path.dropFirst(root.path.count+1)).split(separator:"/").map(String.init)[...]
                if parts.count==1 && ["library","library versions"].contains(url.lastPathComponent.lowercased()){files.skipDescendants();continue}
                if meta.isDirectory==true {
                    rows.append(["directory":parts.joined(separator:"/")])
                    continue
                }
                let ext=url.pathExtension.lowercased()
                guard meta.isRegularFile==true,["aif","aiff","aifc","wav","json"].contains(ext) else {continue}
                if parts.first=="synth",["aif","aiff"].contains(ext),(try? DiskMedia.cloud.isSampler(url)) != true {continue}
                rows.append(["ext":ext,"name":url.lastPathComponent,"path":parts.joined(separator:"/"),
                             "folder":parts.count>1 ? parts.dropLast().joined(separator:"/") : "Qennel",
                             "size":meta.fileSize ?? 0,"date":meta.contentModificationDate?.timeIntervalSince1970 ?? 0])
            }
            return rows
        }
        guard command=="read",let path,!path.utf8.contains(0),["wav","aif","aiff","aifc","json"].contains((path as NSString).pathExtension.lowercased()) else {throw CocoaError(.fileReadInvalidFileName)}
        var url=root
        for part in path.components(separatedBy:"/") {
            guard !part.isEmpty,!part.hasPrefix(".") else {throw CocoaError(.fileReadInvalidFileName)}
            url.appendPathComponent(part)
            guard try url.resourceValues(forKeys:[.isSymbolicLinkKey]).isSymbolicLink==false else {throw CocoaError(.fileReadNoPermission)}
        }
        if try url.resourceValues(forKeys:[.ubiquitousItemDownloadingStatusKey]).ubiquitousItemDownloadingStatus == .notDownloaded {
            try fm.startDownloadingUbiquitousItem(at:url)
            throw NSError(domain:"Qennel",code:1,userInfo:[NSLocalizedDescriptionKey:"downloading from icloud · refresh when ready"])
        }
        if url.pathExtension.lowercased() != "wav" {
            let meta=try url.resourceValues(forKeys:[.isRegularFileKey,.fileSizeKey])
            guard meta.isRegularFile==true,let size=meta.fileSize,(1...2097152).contains(size) else {throw CocoaError(.fileReadCorruptFile)}
            let data=try Data(contentsOf:url)
            if url.pathExtension.lowercased()=="json" {
                guard let json=try JSONSerialization.jsonObject(with:data) as? [String:Any] else {throw CocoaError(.fileReadCorruptFile)}
                return ["ranges":DiskMedia.parameterRanges(json),"source":String(decoding:data,as:UTF8.self),"type":json["type"] as? String ?? "", "kind":json["kind"] as? String ?? ""]
            }
            guard data.prefix(4)==Data("FORM".utf8) else {throw CocoaError(.fileReadCorruptFile)}
            return data.base64EncodedString()
        }
        guard let data=SampleWebView.read(url) else {throw CocoaError(.fileReadCorruptFile)}
        return data.base64EncodedString()
    }

    func close(_ reason:String = "dig closed") {
        generation += 1
        engine?.stop()
        panel?.removeFromSuperview()
        panel?.documentView = nil
        panel = nil
        editor = nil
        engine = nil
        let pending = reply
        reply = nil
        pending?(nil,reason)
    }

    // The web layout owns the sidebar, header and keyboard. The native view
    // fits the measured slot without changing the plugin's aspect ratio.
    private var slot = NSRect.zero
    func position(_ bounds:[Double], in shell:NSView) {
        guard bounds.count == 4, bounds.allSatisfy({$0.isFinite && (0...32768).contains($0)}) else {return}
        slot = NSRect(x:bounds[0],y:bounds[1],width:bounds[2],height:bounds[3])
        layout(in:shell)
    }

    func layout(in shell:NSView) {
        guard let panel, size.width>0, size.height>0 else {return}
        let available = NSRect(x:slot.minX,y:shell.bounds.height-slot.maxY,width:slot.width,height:slot.height).intersection(shell.bounds)
        guard !available.isNull, available.width>20, available.height>20 else {panel.isHidden=true;return}
        // DIG tracks its WAV handles in unscaled window coordinates.
        // Keep 1:1 hit testing even when a compact window needs scrolling.
        let w = min(available.width,size.width), h = min(available.height,size.height)
        let frame = NSRect(x:round(available.midX-w/2),y:floor(available.maxY-h),width:w,height:h)
        panel.isHidden=false
        if panel.frame != frame {panel.frame=frame}
    }

    func open(in shell:NSView, completion:@escaping (Any?,String?)->Void) {
        close()
        let token = generation
        reply = completion
        var desc = Self.component
        guard AudioComponentFindNext(nil,&desc) != nil else {
            return close("dig au not found · install dig by ramzoid (audio unit) and reopen qennel")
        }
        DispatchQueue.main.asyncAfter(deadline:.now()+25){ [weak self] in
            if self?.generation == token && self?.reply != nil { self?.close("dig timed out · try again") }
        }
        AVAudioUnit.instantiate(with:Self.component,options:[.loadInProcess]) { [weak self] unit,error in
            DispatchQueue.main.async {
                guard let self, self.generation == token else {return}
                guard let unit else {return self.close(error?.localizedDescription ?? "could not load dig")}
                let engine = AVAudioEngine()
                self.engine = engine
                engine.attach(unit)
                guard engine.outputNode.outputFormat(forBus:0).sampleRate>0 else {return self.close("choose an audio output before opening dig")}
                engine.connect(unit,to:engine.mainMixerNode,format:nil)
                do { try engine.start() } catch { return self.close(error.localizedDescription) }
                unit.auAudioUnit.requestViewController { [weak self] controller in
                    DispatchQueue.main.async {
                        guard let self,self.generation == token else {return}
                        guard let controller else {return self.close("dig did not provide an editor")}
                        let view = controller.view
                        var size = view.frame.size
                        if size.width<100 || size.height<100 {size=controller.preferredContentSize}
                        guard size.width>=100,size.height>=100 else {return self.close("dig editor has no size")}
                        self.editor = controller
                        self.size = size
                        let panel = NSScrollView()
                        panel.drawsBackground = false
                        panel.hasHorizontalScroller = true
                        panel.hasVerticalScroller = true
                        panel.scrollerStyle = .overlay
                        panel.autohidesScrollers = true
                        panel.borderType = .noBorder
                        let holder = NSView(frame:NSRect(origin:.zero,size:size))
                        view.frame = holder.bounds
                        holder.addSubview(view)
                        panel.documentView = holder
                        self.panel = panel
                        shell.addSubview(panel)
                        self.layout(in:shell)
                        holder.scroll(NSPoint(x:0,y:max(0,size.height-panel.contentSize.height)))
                        let pending = self.reply
                        self.reply = nil
                        pending?(true,nil)
                    }
                }
            }
        }
    }
}
