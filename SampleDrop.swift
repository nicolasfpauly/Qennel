import Cocoa
import WebKit

/// Receive single AU exports in AppKit before WebKit creates a DataTransfer.
/// Other drags (including keyboard swaps and Finder folders) belong to WebKit.
final class SampleWebView: WKWebView {
    var editor: NSRect?
    var digsTarget: NSRect?
    var libraryTargets = [String:NSRect]()
    private func folder(at point:NSPoint)->String? {
        libraryTargets.first { $0.value.contains(point) }?.key
    }
    private func accepts(_ p:NSPoint)->Bool {
        editor?.contains(p)==true || digsTarget?.contains(p)==true || folder(at:p) != nil
    }
    private var dragWatch:Any?
    private var nativeDrag = false
    private var session = UUID()
    private var previous = NSPoint(x:-1,y:-1)
    private let work = OperationQueue()

    func setEditor(_ rect:NSRect?) {
        if rect == nil || editor == nil { session=UUID() }
        editor=rect
        if rect == nil {
            digsTarget=nil;libraryTargets.removeAll();nativeDrag=false
            if let watch=dragWatch {NSEvent.removeMonitor(watch);dragWatch=nil}
        } else if dragWatch == nil {
            // Give feedback even when the AU never starts a system drag.
            var start:NSPoint?
            dragWatch=NSEvent.addLocalMonitorForEvents(matching:[.leftMouseDown,.leftMouseDragged,.leftMouseUp]){[weak self] e in
                guard let self,e.window===self.window else {return e}
                let p=e.locationInWindow
                if e.type == .leftMouseDown {
                    start=self.superview?.subviews.contains(where:{$0 is NSScrollView && !$0.isHidden && $0.frame.contains(p)}) == true ? p:nil
                } else if e.type == .leftMouseUp { start=nil }
                else if let origin=start,abs(p.x-origin.x)>12 {
                    start=nil
                    self.event("gesture")
                }
                return e
            }
        }
    }

    func enableDrops() {
        registerForDraggedTypes(registeredDraggedTypes + [.fileURL] + NSFilePromiseReceiver.readableDraggedTypes.map { NSPasteboard.PasteboardType($0) })
    }

    private func point(_ drag:NSDraggingInfo)->NSPoint {
        let p=convert(drag.draggingLocation,from:nil)
        return NSPoint(x:p.x,y:isFlipped ? p.y : bounds.height-p.y)
    }

    private func wav(_ board:NSPasteboard)->URL? {
        guard let urls=board.readObjects(forClasses:[NSURL.self],options:[.urlReadingFileURLsOnly:true]) as? [URL],
              urls.count==1,urls[0].pathExtension.lowercased()=="wav" else {return nil}
        return urls.first
    }

    private func promised(_ board:NSPasteboard)->Bool {
        board.availableType(from:NSFilePromiseReceiver.readableDraggedTypes.map{NSPasteboard.PasteboardType($0)}) != nil
    }

    private func event(_ mode:String,_ p:NSPoint = .zero,_ extra:[String:Any]=[:]) {
        var args=extra
        args["mode"]=mode;args["x"]=p.x;args["y"]=p.y
        callAsyncJavaScript("window.sampleDrop?.(event)",arguments:["event":args],in:nil,in:.page,completionHandler:nil)
    }

    override func draggingEntered(_ sender:NSDraggingInfo)->NSDragOperation {
        let board=sender.draggingPasteboard
        nativeDrag=editor != nil && (promised(board) || wav(board) != nil)
        if editor != nil {event(nativeDrag ? "entered":"other",point(sender))}
        guard nativeDrag else {return super.draggingEntered(sender)}
        previous=NSPoint(x:-1,y:-1)
        return draggingUpdated(sender)
    }

    override func draggingUpdated(_ sender:NSDraggingInfo)->NSDragOperation {
        guard nativeDrag else {return super.draggingUpdated(sender)}
        let p=point(sender),inside=accepts(p)
        if p != previous {event(inside ? "hover":"leave",p);previous=p}
        return inside ? .copy : []
    }

    override func draggingExited(_ sender:NSDraggingInfo?) {
        if nativeDrag {event("leave");nativeDrag=false}
        else {super.draggingExited(sender)}
    }

    override func prepareForDragOperation(_ sender:NSDraggingInfo)->Bool {
        nativeDrag ? accepts(point(sender)) : super.prepareForDragOperation(sender)
    }

    override func performDragOperation(_ sender:NSDraggingInfo)->Bool {
        guard nativeDrag else {return super.performDragOperation(sender)}
        let p=point(sender),board=sender.draggingPasteboard,token=session
        guard accepts(p) else {return false}
        // File promises may resolve after the user has scrolled the sidebar.
        let destination=folder(at:p)
        event("begin",p)
        if let url=wav(board), FileManager.default.fileExists(atPath:url.path) {
            // The source may remove its temporary file as soon as the drag ends.
            deliver(Self.read(url),url.lastPathComponent,p,token,destination)
            return true
        }
        guard let receivers=board.readObjects(forClasses:[NSFilePromiseReceiver.self],options:nil) as? [NSFilePromiseReceiver],
              receivers.count==1,let receiver=receivers.first,receiver.fileTypes.count==1 else {
            event("error",p);return false
        }
        let dir=FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        do {try FileManager.default.createDirectory(at:dir,withIntermediateDirectories:false)}
        catch {event("error",p);return false}
        receiver.receivePromisedFiles(atDestination:dir,options:[:],operationQueue:work){[weak self] url,error in
            defer {try? FileManager.default.removeItem(at:dir)}
            let valid=error==nil && url.deletingLastPathComponent().resolvingSymlinksInPath().path==dir.resolvingSymlinksInPath().path
            let data=valid ? Self.read(url):nil
            DispatchQueue.main.async {self?.deliver(data,url.lastPathComponent,p,token,destination)}
        }
        return true
    }

    override func concludeDragOperation(_ sender:NSDraggingInfo?) {
        if nativeDrag {nativeDrag=false}
        else {super.concludeDragOperation(sender)}
    }

    nonisolated static func read(_ url:URL)->Data? {
        guard url.isFileURL,url.pathExtension.lowercased()=="wav",
              let info=try? url.resourceValues(forKeys:[.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey]),
              info.isRegularFile==true,info.isSymbolicLink==false,let size=info.fileSize,(12...64000000).contains(size),
              let file=try? FileHandle(forReadingFrom:url) else {return nil}
        defer {try? file.close()}
        guard let data=try? file.read(upToCount:size),data.count==size,
              data.prefix(4)==Data("RIFF".utf8),data[8..<12]==Data("WAVE".utf8) else {return nil}
        return data
    }

    private func deliver(_ data:Data?,_ name:String,_ p:NSPoint,_ token:UUID,_ destination:String?) {
        guard session==token,editor != nil else {return}
        guard let data else {return event("error",p)}
        event("file",p,["name":name,"bytes":data.base64EncodedString(),"folder":destination ?? ""])
    }
}
