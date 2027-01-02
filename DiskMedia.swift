import CryptoKit
import Accelerate
import Cocoa
import AVFoundation
import SQLite3
import UniformTypeIdentifiers

// Paths accepted by the bridge are opaque handles into the last disk scan.
struct DiskAudio {
    let url:URL, group:String, size:Int, date:Date, frames:Int, rate:Double
    var loop:Bool { group=="loops" }
    init(_ u:URL,_ kind:String)throws {
        url=u;group=kind
        let a=try u.resourceValues(forKeys:[.fileSizeKey,.contentModificationDateKey,.isRegularFileKey,.isSymbolicLinkKey])
        guard a.isRegularFile==true,a.isSymbolicLink==false,let n=a.fileSize,n>0,n<160_000_000,let d=a.contentModificationDate else{throw Problem("invalid audio file")}
        size=n;date=d
        if kind=="loops" {
            let h=try FileHandle(forReadingFrom:u);defer{try? h.close()}
            let b=try h.read(upToCount:12) ?? Data()
            try ensure(b.count==12 && b.prefix(4)==Data("LOP1".utf8),"unknown loop format")
            frames=b[4..<8].reversed().reduce(0){$0*256+Int($1)}
            rate=44100
            try ensure(frames>0 && frames<=0xf23fa0 && n==44+512*8+frames*8+4,"invalid loop size")
        } else {
            let f=try AVAudioFile(forReading:u)
            frames=Int(f.length);rate=f.processingFormat.sampleRate
            try ensure(frames>0 && rate>=8000 && rate<=192000 && frames<=Int(rate)*600 && (1...2).contains(f.processingFormat.channelCount),"unsupported audio")
            if kind=="tape" {try ensure(rate==44100 && f.processingFormat.channelCount==1,"unexpected tape format")}
        }
    }
    func check()throws {
        let a=try URL(fileURLWithPath:url.path).resourceValues(forKeys:[.isSymbolicLinkKey,.fileSizeKey,.contentModificationDateKey])
        try ensure(a.isSymbolicLink==false && a.fileSize==size && a.contentModificationDate==date,"file changed. refresh the disk.")
    }
    func pcm(_ start:Int,_ count:Int)throws -> Data {
        try ensure(start>=0 && start<frames && count>0 && count<=2_000_000,"invalid playback range")
        let n=min(count,frames-start)
        var out=[Int16](repeating:0,count:n)
        if loop {
            let f=try FileHandle(forReadingFrom:url);defer{try? f.close()}
            var base=start/4096*4096
            try f.seek(toOffset:UInt64(4140+8*base))
            while base<start+n {
                let stride=min(4096,frames-base)
                let b=try f.read(upToCount:stride*8) ?? Data()
                try ensure(b.count==stride*8,"incomplete loop")
                b.withUnsafeBytes{ raw in
                    let s=raw.bindMemory(to:Int16.self)
                    for i in max(base,start)..<min(base+stride,start+n) {
                        let j=i-base
                        let sum=Int(s[j])+Int(s[j+stride])+Int(s[j+2*stride])+Int(s[j+3*stride])
                        out[i-start]=Int16(clamping:sum/2)
                    }
                }
                base+=stride
            }
        } else {
            let f=try AVAudioFile(forReading:url)
            guard let buf=AVAudioPCMBuffer(pcmFormat:f.processingFormat,frameCapacity:AVAudioFrameCount(n)),let p=buf.floatChannelData else{throw Problem("unsupported audio format")}
            f.framePosition=AVAudioFramePosition(start)
            try f.read(into:buf,frameCount:AVAudioFrameCount(n))
            try ensure(buf.frameLength==n,"incomplete audio")
            let stereo=f.processingFormat.channelCount==2
            for i in 0..<n {
                let x=stereo ? (p[0][i]+p[1][i])*0.5 : p[0][i]
                if x.isFinite {out[i]=Int16(max(-32768,min(32767,x*32768)))}
            }
        }
        return out.withUnsafeBytes{Data($0)}
    }
}

// Only the serial disk queue touches these files. One replaceable cache per
// lane, with no PCM or file paths. The OP-1 may reuse FAT modification dates.
private struct TapeEnvelope: Codable {
    let version:Int, frames:Int, bytes:Int, modified:Date, layout:[[Int]]
    let mount:String
    var peaks:Data
}

private final class TapePeaks {
    static let strideFrames=256, block=1024
    private let url:URL?
    private let audio:DiskAudio
    private var record:TapeEnvelope
    private var ranges=[Range<Int>]()
    private var next=0
    private var preview:Data?
    private(set) var framesRead=0
    private static let boot:String = {
        var size=0
        guard sysctlbyname("kern.bootsessionuuid",nil,&size,nil,0)==0,size>1 else{return UUID().uuidString}
        var bytes=[CChar](repeating:0,count:size)
        guard sysctlbyname("kern.bootsessionuuid",&bytes,&size,nil,0)==0 else{return UUID().uuidString}
        return String(cString:bytes)
    }()
    static func folder()->URL? {
        guard let root=fm.urls(for:.cachesDirectory,in:.userDomainMask).first else{return nil}
        let dir=root.appendingPathComponent("design.nfp.Qennel/TapePeaks-v1",isDirectory:true)
        guard !dir.resolvingSymlinksInPath().path.hasPrefix("/Volumes/") else{return nil}
        do{try fm.createDirectory(at:dir,withIntermediateDirectories:true);return dir}catch{return nil}
    }
    init(_ f:DiskAudio,lane:Int,clips:[[Int]]?,mount:UInt64,folder:URL?,force:Bool){
        audio=f
        let url=folder?.appendingPathComponent("track-\(lane+1).plist")
        self.url=url
        let layout=clips?.filter{$0[1]==lane}.sorted{$0[2]<$1[2]} ?? [[-1,lane,0,f.frames]]
        let stride=Self.strideFrames
        let bins=(f.frames+stride-1)/stride
        record=TapeEnvelope(version:1,frames:f.frames,bytes:f.size,modified:f.date,layout:layout,
                            mount:"\(Self.boot)-\(mount)",peaks:Data(count:bins*2))
        // Coalesce adjacent bins, then split long audio into ~6 s reads.
        var spans=[Range<Int>]()
        for c in layout {
            let lo=c[2]/stride,hi=(c[3]+stride-1)/stride
            if let last=spans.last,lo<=last.upperBound {
                spans[spans.count-1]=last.lowerBound..<max(hi,last.upperBound)
            }else{spans.append(lo..<hi)}
        }
        for span in spans {
            var lo=span.lowerBound
            while lo<span.upperBound {
                let hi=min(lo+Self.block,span.upperBound)
                ranges.append(lo..<hi);lo=hi
            }
        }
        guard !force,let url=url,let info=try? url.resourceValues(forKeys:[.fileSizeKey,.isSymbolicLinkKey]),
              info.isSymbolicLink==false,(info.fileSize ?? Int.max)<2_000_000,
              let bytes=try? Data(contentsOf:url),let saved=try? PropertyListDecoder().decode(TapeEnvelope.self,from:bytes),
              saved.version==record.version,saved.layout==layout,saved.frames==f.frames,
              saved.bytes==f.size,saved.modified==f.date,saved.peaks.count==bins*2 else{return}
        // A new USB mount must revalidate the audio even if the index is identical.
        preview=saved.peaks
        if saved.mount==record.mount {record=saved;next=ranges.count}
    }
    func step()throws -> Obj {
        let lo:Int,part:Data
        if let old=preview {
            lo=0;part=old;preview=nil
        }else if next<ranges.count{
            let range=ranges[next],stride=Self.strideFrames
            lo=range.lowerBound
            let start=lo*stride,count=min(audio.frames,range.upperBound*stride)-start
            let file=try AVAudioFile(forReading:audio.url)
            guard let buffer=AVAudioPCMBuffer(pcmFormat:file.processingFormat,frameCapacity:AVAudioFrameCount(count)),
                  let samples=buffer.floatChannelData?[0] else{throw Problem("invalid tape format")}
            file.framePosition=AVAudioFramePosition(start)
            try file.read(into:buffer,frameCount:AVAudioFrameCount(count))
            try ensure(Int(buffer.frameLength)==count,"incomplete tape read")
            framesRead+=count
            var chunk=Data(capacity:range.count*2)
            for i in 0..<range.count {
                var peak:Float=0
                vDSP_maxv(samples+i*stride,1,&peak,vDSP_Length(min(stride,count-i*stride)))
                let v=peak.isFinite ? Int(max(0,min(1,peak))*32767):0
                chunk.append(UInt8(v&255));chunk.append(UInt8(v>>8))
            }
            part=chunk
            record.peaks.replaceSubrange((lo*2)..<(range.upperBound*2),with:part)
            next+=1
            if next==ranges.count,let url=url {
                try audio.check()
                let encoder=PropertyListEncoder();encoder.outputFormat = .binary
                if let bytes=try? encoder.encode(record){try? bytes.write(to:url,options:.atomic)}
            }
        }else{lo=0;part=Data()}
        return ["bin":lo,"peaks":part.base64EncodedString(),"done":next==ranges.count,
                "progress":Double(next)/Double(max(1,ranges.count))]
    }
}

struct TapeIndex {
    var clips=[[Int]](), markers=[Int]()
    init(_ file:URL,_ lengths:[Int])throws {
        let attr=try file.resourceValues(forKeys:[.fileSizeKey,.isRegularFileKey,.isSymbolicLinkKey])
        try ensure(attr.isRegularFile==true && attr.isSymbolicLink==false && (attr.fileSize ?? Int.max)<=8_388_608,"invalid tape.db")
        let copy=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try Data(contentsOf:file).write(to:copy,options:.withoutOverwriting)
        defer{try? fm.removeItem(at:copy)}
        var db:OpaquePointer?
        defer{sqlite3_close(db)}
        try ensure(sqlite3_open_v2(copy.path,&db,SQLITE_OPEN_READONLY,nil)==SQLITE_OK,"cannot read tape.db")
        sqlite3_exec(db,"PRAGMA trusted_schema=OFF",nil,nil,nil)
        func query(_ sql:String)throws -> [[Int]] {
            var st:OpaquePointer?
            defer{sqlite3_finalize(st)}
            try ensure(sqlite3_prepare_v2(db,sql,-1,&st,nil)==SQLITE_OK,"unknown tape.db schema")
            var rows=[[Int]]()
            while true {
                let code=sqlite3_step(st)
                if code==SQLITE_DONE{return rows}
                try ensure(code==SQLITE_ROW && rows.count<4096,"invalid tape index")
                rows.append((0..<sqlite3_column_count(st)).map{Int(sqlite3_column_int64(st,$0))})
            }
        }
        clips=try query("select id,ch,start,stop from clips order by ch,start limit 4097")
        for c in clips {try ensure(lengths.indices.contains(c[1]) && c[2]>=0 && c[3]>c[2] && c[3]<=lengths[c[1]],"invalid clip range")}
        markers=(try? query("select loop,loop_in,loop_out,pos,track from tape limit 1").first) ?? []
    }
}

final class DiskMedia {
    static let shared=DiskMedia()
    private let work=DispatchQueue(label:"qennel.disk")
    private var key:UInt64?, items=[String:DiskAudio](), tracks=[String](), index:TapeIndex?
    private var waves=[String:TapePeaks]()
    private var folders=Set<String>()
    private let types=["clips","loops","recordings","files"]
    private var localDisk:URL?
    private func clear(){localDisk=nil;waves.removeAll();key=nil;folders.removeAll();items.removeAll();tracks=[];index=nil}
    private func drive()->Volume? {
        let all=Volume.all().filter{$0.id.opusCandidate}
        return all.count==1 ? all.first : nil
    }
    private func safe(_ u:URL,_ root:URL)throws {
        let path=u.standardizedFileURL.path
        try ensure(path.hasPrefix(root.standardizedFileURL.path+"/") && u.resolvingSymlinksInPath().path==path,"unsafe disk path")
    }
    // Raw DIG exports live outside the OP-1 mirror. Only derived files are synced.
    private func saveDig(_ root:URL,_ name:String,_ bytes:Data)throws -> String {
        let stem=(name as NSString).deletingPathExtension
        try ensure(!stem.isEmpty && !name.hasPrefix(".") && !name.contains("/") && !name.utf8.contains(0) && name.lowercased().hasSuffix(".wav") && bytes.count<=64000000 && bytes.count>=44 && bytes.starts(with:Data("RIFF".utf8)) && bytes[8..<12]==Data("WAVE".utf8),"choose a wav up to 64 mb")
        let temp=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString+".wav")
        try bytes.write(to:temp,options:.withoutOverwriting)
        defer {try? fm.removeItem(at:temp)}
        _=try DiskAudio(temp,"digs")
        let dir=root.appendingPathComponent("DIG Chops")
        try safe(dir,root)
        try fm.createDirectory(at:dir,withIntermediateDirectories:true)
        for n in 1...999 {
            let file=n==1 ? name:stem+" "+String(n)+".wav"
            let dest=dir.appendingPathComponent(file)
            try safe(dest,root)
            if fm.fileExists(atPath:dest.path){
                if fm.contentsEqual(atPath:temp.path,andPath:dest.path){return file}
                continue
            }
            try bytes.write(to:dest,options:.withoutOverwriting)
            try ensure(try Data(contentsOf:dest)==bytes,"dig verification failed")
            return file
        }
        throw Problem("choose a different wav name")
    }
    func scan(_ root:URL,libraryOnly:Bool=false,includeDigs:Bool=false)throws -> Obj {
        clear()
        var rows=[Obj](),skipped=0
        func add(_ url:URL,_ group:String)throws -> String {
            try safe(url,root)
            let f=try DiskAudio(url,group),id=UUID().uuidString
            items[id]=f
            rows.append(["id":id,"name":url.lastPathComponent,"group":group,"path":String(url.standardizedFileURL.path.dropFirst(root.standardizedFileURL.path.count+1)),"frames":f.frames,"rate":f.rate,"bytes":f.size])
            return id
        }
        if !libraryOnly {
        for n in 1...4 {tracks.append(try add(root.appendingPathComponent("tape/track_\(n).aif"),"tape"))}
        let db=root.appendingPathComponent("tape.db")
        if fm.fileExists(atPath:db.path){try safe(db,root)}
        index=try? TapeIndex(db,tracks.map{items[$0]!.frames})
        }
        for group in types {
            let dir=root.appendingPathComponent("library/"+group)
            guard fm.fileExists(atPath:dir.path) else{continue}
            try safe(dir,root)
            guard let list=fm.enumerator(at:dir,includingPropertiesForKeys:[.isSymbolicLinkKey],options:group=="files" ? [.skipsHiddenFiles]:[.skipsHiddenFiles,.skipsSubdirectoryDescendants]) else{continue}
            guard (try? dir.resourceValues(forKeys:[.isDirectoryKey]).isDirectory)==true else{continue}
            folders.insert(group)
            for case let u as URL in list {
                if rows.count>=4096 {break}
                if (try? u.resourceValues(forKeys:[.isSymbolicLinkKey]).isSymbolicLink) != false {list.skipDescendants();continue}
                if group=="files",u.hasDirectoryPath {
                    try safe(u,root)
                    folders.insert(String(u.standardizedFileURL.path.dropFirst(root.standardizedFileURL.path.count+9)))
                    continue
                }
                if !(group=="loops" ? ["loop"]:["wav","aif","aiff","aifc"]).contains(u.pathExtension.lowercased()){continue}
                do {_ = try add(u.standardizedFileURL,group)}catch{skipped+=1}
            }
        }
        if includeDigs {
            let dir=root.appendingPathComponent("DIG Chops")
            if let urls=try? fm.contentsOfDirectory(at:dir,includingPropertiesForKeys:nil,options:.skipsHiddenFiles){
                for u in urls where u.pathExtension.lowercased()=="wav" {
                    do {_ = try add(u,"digs")}catch{skipped+=1}
                }
            }
        }
        return ["rows":rows,"folders":folders.sorted(),"skipped":skipped,"indexed":index != nil,"clips":index?.clips ?? [],"markers":index?.markers ?? []]
    }
    private func archive(_ root:URL,_ files:[URL],_ title:String)throws -> URL {
        let out=ProcessInfo.processInfo.environment["QENNEL_HOME"]==nil ? fm.homeDirectoryForCurrentUser.appendingPathComponent("Music/Qennel"):Library().home
        let dir=out.appendingPathComponent(title+" "+ISO8601DateFormatter().string(from:Date()).replacingOccurrences(of:":",with:"-")+" "+UUID().uuidString.prefix(5))
        try ensure(!dir.resolvingSymlinksInPath().path.hasPrefix("/Volumes/"),"choose local music storage")
        try fm.createDirectory(at:dir,withIntermediateDirectories:true)
        for file in files {
            try safe(file,root)
            let u=dir.appendingPathComponent(file.lastPathComponent)
            let data=try Data(contentsOf:file)
            try data.write(to:u,options:.withoutOverwriting)
            let saved=try Data(contentsOf:u)
            try ensure(saved==data,"backup verification failed")
        }
        return dir
    }
    // Resolve only files enumerated on this mount. Never accept a device path from the web view.
    private func synthFiles(_ root:URL,drum:Bool=false)throws -> [String:URL] {
        var files=[String:URL]()
        let keys:Set<URLResourceKey>=[.isDirectoryKey,.isSymbolicLinkKey,.isRegularFileKey,.fileSizeKey]
        func children(_ dir:URL)throws->[URL] {
            try safe(dir,root)
            return try fm.contentsOfDirectory(at:dir,includingPropertiesForKeys:Array(keys),options:.skipsHiddenFiles)
        }
        for sub in (drum ? ["drum","presets/drum"] : ["synth","presets/synth"]) {
            let base=root.appendingPathComponent(sub)
            guard fm.fileExists(atPath:base.path) else{continue}
            for folder in try children(base) {
                let attrs=try folder.resourceValues(forKeys:keys)
                guard attrs.isDirectory==true,attrs.isSymbolicLink==false else{continue}
                for file in try children(folder) where ["aif","aiff","aifc"].contains(file.pathExtension.lowercased()) {
                    let a=try file.resourceValues(forKeys:keys)
                    guard a.isRegularFile==true,a.isSymbolicLink==false,let n=a.fileSize,n>0,n<=2097152 else{continue}
                    let id=folder.lastPathComponent+"/"+file.lastPathComponent
                    try ensure(files[id]==nil,"ambiguous preset path · "+id)
                    files[id]=file
                }
            }
        }
        return files
    }
    private func copyPresets(_ files:[URL],_ root:URL,_ out:URL,_ current:()throws->Void)throws {
        for file in files {
            try current()
            try safe(file,root)
            let folder=out.appendingPathComponent(file.deletingLastPathComponent().lastPathComponent)
            try fm.createDirectory(at:folder,withIntermediateDirectories:true)
            let dest=folder.appendingPathComponent(file.lastPathComponent)
            try safe(dest,out)
            let bytes=try Data(contentsOf:file)
            try ensure(bytes.count>=12 && bytes.prefix(4)==Data("FORM".utf8) &&
                ["AIFC","AIFF"].contains(String(decoding:bytes[8..<12],as:UTF8.self)),"invalid preset · "+file.lastPathComponent)
            try bytes.write(to:dest,options:.withoutOverwriting)
            let check=try Data(contentsOf:dest)
            try ensure(check==bytes,"preset backup verification failed")
        }
        try current()
    }
    private func editPreset(_ file:URL,_ root:URL,_ backup:URL,_ newName:String?,_ fingerprint:String,_ current:()throws->Void)throws {
        try current()
        try safe(file,root)
        let folder=file.deletingLastPathComponent()
        var target:URL?
        if let name=newName {
            try ensure(Self.valid(name,limit:32) && !name.contains(".") && !name.contains("\n"),"invalid preset name")
            let dest=folder.appendingPathComponent(name).appendingPathExtension(file.pathExtension)
            try safe(dest,root)
            let names=try fm.contentsOfDirectory(atPath:folder.path)
            try ensure(!names.contains{($0 as NSString).deletingPathExtension.lowercased()==name.lowercased()},"name already taken")
            target=dest
        }
        try copyPresets([file],root,backup,current)
        let saved=backup.appendingPathComponent(folder.lastPathComponent).appendingPathComponent(file.lastPathComponent)
        let bytes=try Data(contentsOf:saved)
        try ensure(Self.presetHash(bytes)==fingerprint,"preset changed · refresh and try again")
        try current()
        try safe(file,root)
        try ensure(fm.contentsEqual(atPath:file.path,andPath:saved.path),"preset changed since backup")
        if let dest=target {
            try fm.moveItem(at:file,to:dest)
            try ensure(fm.contentsEqual(atPath:dest.path,andPath:saved.path),"check renamed file · original backed up on mac")
        }else{
            try fm.removeItem(at:file)
        }
        try current()
        try ensure(!fm.fileExists(atPath:file.path),"check disk · original backed up on mac")
    }
    private static func presetHash(_ bytes:Data)->String {
        SHA256.hash(data:bytes).map{String(format:"%02x",$0)}.joined()
    }
    // Only sample-bearing synth patches belong in the sampler browser.
    func isSampler(_ file:URL)throws -> Bool {
        let stream=try FileHandle(forReadingFrom:file)
        defer { try? stream.close() }
        let header=try stream.read(upToCount:12) ?? Data()
        guard header.count==12,header.starts(with:"FORM".utf8) else{return false}
        for _ in 0..<128 {
            guard let tag=try stream.read(upToCount:8),tag.count==8 else{return false}
            let count=tag.suffix(4).reduce(0){$0*256+Int($1)}
            guard count<=2097152 else{return false}
            if tag.starts(with:"APPL".utf8),count>4,count<=65536,
               let bytes=try stream.read(upToCount:count) {
                if bytes.starts(with:"op-1".utf8) {
                    var json=Data(bytes.dropFirst(4))
                    while json.last==0 {json.removeLast()}
                    let obj=(try? JSONSerialization.jsonObject(with:json)) as? Obj
                    return (obj?["type"] as? String)?.lowercased()=="sampler"
                }
                if count%2==1 {_ = try stream.read(upToCount:1)}
            } else {
                try stream.seek(toOffset:stream.offset()+UInt64(count+count%2))
            }
        }
        return false
    }

    private func devicePresets(_ req:Obj)throws->Any {
        guard let v=drive(),v.id.pid==2 else{throw Problem("connect the original op-1 in disk mode, then click on device")}
        let mount=String(v.key)
        let drum=req["family"] as? String=="drum"
        let files=try synthFiles(v.url,drum:drum)
        if let id=req["preview"] as? String {
            guard let file=files[id],req["mount"] as? String==mount else{throw Problem("disk changed · refresh")}
            try safe(file,v.url)
            let bytes=try Data(contentsOf:file)
            try ensure(bytes.count<=2097152 && drive()?.key==v.key,"disk changed · refresh")
            return bytes.base64EncodedString()
        }
        if drum || req["family"] as? String=="sampler" {
            var sounds=[Obj]()
            for id in files.keys.sorted(){
                guard let f=files[id] else{continue}
                if !drum {
                    try safe(f,v.url)
                    guard try isSampler(f) else{continue}
                }
                sounds.append(["file":id,"name":f.deletingPathExtension().lastPathComponent,"engine":f.deletingLastPathComponent().lastPathComponent])
            }
            try ensure(drive()?.key==v.key,"disk changed · refresh")
            return ["mount":mount,"rows":sounds] as Obj
        }
        if let id=req["edit"] as? String {
            guard let file=files[id],req["mount"] as? String==mount,drive()?.key==v.key else{throw Problem("disk changed · refresh on device")}
            try safe(file,v.url)
            guard let action=req["action"] as? String else{throw Problem("missing preset action")}
            if action=="inspect"{return Self.presetHash(try Data(contentsOf:file))}
            let name=req["name"] as? String
            guard let hash=req["expected"] as? String,action=="delete" || (action=="rename" && name != nil) else{throw Problem("invalid preset action")}
            let dir=try archive(v.url,[],"before preset "+action)
            try editPreset(file,v.url,dir,action=="rename" ? name:nil,hash){
                try ensure(self.drive()?.key==v.key,"disk changed · check preset before retrying")
            }
            return dir.lastPathComponent
        }
        if let id=req["reveal"] as? String {
            guard let file=files[id],req["mount"] as? String==mount,drive()?.key==v.key else{throw Problem("refresh on device first")}
            try safe(file,v.url)
            DispatchQueue.main.async{NSWorkspace.shared.activateFileViewerSelecting([file])}
            return true
        }
        if let ids=req["files"] as? [String] {
            try ensure(req["mount"] as? String==mount && !ids.isEmpty && Set(ids).count==ids.count,"disk changed · refresh on device")
            let urls=try ids.map{ id -> URL in
                guard let file=files[id] else{throw Problem("preset changed · refresh on device")}
                return file
            }
            let out=try archive(v.url,[],"synth presets")
            try copyPresets(urls,v.url,out){try ensure(self.drive()?.key==v.key,"disk disconnected · backup incomplete")}
            DispatchQueue.main.async{NSWorkspace.shared.activateFileViewerSelecting([out])}
            return urls.count
        }
        let rows=try files.keys.sorted().map{ id -> Obj in
            let file=files[id]!
            let size=try file.resourceValues(forKeys:[.fileSizeKey]).fileSize ?? 0
            return ["file":id,"name":file.deletingPathExtension().lastPathComponent,"engine":file.deletingLastPathComponent().lastPathComponent,"size":size]
        }
        try ensure(drive()?.key==v.key,"disk changed · refresh on device")
        return ["mount":mount,"rows":rows] as Obj
    }
    static let cloud=DiskMedia()
    private var mirror:URL?
    // A marked zero-frame drum AIF references audio held internally by the OP-1.
    // Never replace an archived waveform with the device's metadata-only export.
    private static func kitInfo(_ url:URL)throws->(marked:Bool,audio:Bool,settings:NSDictionary?) {
        let h=try FileHandle(forReadingFrom:url)
        defer{try? h.close()}
        var marked=false,audio=false,settings:NSDictionary?
        let size=try h.seekToEnd()
        try h.seek(toOffset:0)
        guard let head=try h.read(upToCount:12),head.count==12,head.starts(with:"FORM".utf8) else{return (false,false,nil)}
        for _ in 0..<128 {
            guard let tag=try h.read(upToCount:8),tag.count==8 else{break}
            let n=tag.suffix(4).reduce(0){$0*256+Int($1)}
            let offset=try h.offset()
            guard offset+UInt64(n)<=size else{break}
            if tag.starts(with:"SSND".utf8){audio=n>8}
            if tag.starts(with:"APPL".utf8),n<=65536,var chunk=try h.read(upToCount:n){
                if chunk.starts(with:"kenlkit ".utf8){marked=true}
                if chunk.starts(with:"op-1".utf8){
                    while chunk.last==0 {chunk.removeLast()}
                    settings=(try? JSONSerialization.jsonObject(with:Data(chunk.dropFirst(4)))) as? NSDictionary
                }
            }
            try h.seek(toOffset:offset+UInt64(n+n%2))
        }
        return (marked,audio,settings)
    }
    private var matchedPresets=[String]()

    // Three-way comparison. Only write to the Mac. Never propagate deletions.
    private func compareLibrary(_ source:URL,_ target:URL,_ apply:Bool,_ current:()throws->Void)throws->[String] {
        try safe(source.appendingPathComponent("library"),source)
        let from=source.appendingPathComponent("library"),to=target.appendingPathComponent("library")
        try safe(to,target)
        let indexURL=to.appendingPathComponent(".qennel-index.json")
        try safe(indexURL,target)
        func digest(_ url:URL)throws->String {
            let h=try FileHandle(forReadingFrom:url)
            defer{try? h.close()}
            var sha=SHA256()
            while let chunk=try h.read(upToCount:524288),!chunk.isEmpty{sha.update(data:chunk)}
            return Data(sha.finalize()).base64EncodedString()
        }
        let old=fm.fileExists(atPath:indexURL.path) ? try JSONDecoder().decode([String:String].self,from:Data(contentsOf:indexURL)) : [:]
        var next=[String:String](),changes=[String](),failed=false
        let history=target.appendingPathComponent("Library Versions/"+UUID().uuidString)
        guard let entries=fm.enumerator(at:from,includingPropertiesForKeys:[.isSymbolicLinkKey,.isDirectoryKey,.isRegularFileKey],options:.skipsHiddenFiles,errorHandler:{_,_ in failed=true;return false}) else {throw Problem("cannot read library")}
        for case let file as URL in entries {
            let meta=try file.resourceValues(forKeys:[.isSymbolicLinkKey,.isDirectoryKey,.isRegularFileKey])
            if meta.isSymbolicLink != false {entries.skipDescendants();continue}
            let prefix=from.resolvingSymlinksInPath().path+"/"
            let absolute=file.resolvingSymlinksInPath().path
            try ensure(absolute.hasPrefix(prefix),"outside library")
            let path=String(absolute.dropFirst(prefix.count))
            let dest=to.appendingPathComponent(path)
            try safe(file,source);try safe(dest,target)
            if meta.isDirectory==true {
                if apply {try fm.createDirectory(at:dest,withIntermediateDirectories:true)}
                continue
            }
            guard meta.isRegularFile==true else{continue}
            let hash=try digest(file),prior=old[path]
            next[path]=hash
            let local=fm.fileExists(atPath:dest.path) ? try digest(dest):nil
            if local==hash {continue}
            if prior==hash {changes.append("icloud edit · "+path);continue}
            let conflict=local != prior
            changes.append((conflict ? "conflict · ":prior==nil ? "new · ":"changed · ")+path)
            if !apply {continue}
            try current()
            let archive=history.appendingPathComponent(path)
            if conflict || local != nil {
                try safe(archive,target)
                try fm.createDirectory(at:archive.deletingLastPathComponent(),withIntermediateDirectories:true)
                try fm.copyItem(at:conflict ? file:dest,to:archive)
                try ensure(try digest(archive)==(conflict ? hash:local),"version verification failed")
                if conflict {continue}
            }
            let bytes=try Data(contentsOf:file)
            try ensure(Data(SHA256.hash(data:bytes)).base64EncodedString()==hash,"disk changed · retry")
            try safe(dest,target)
            if let local {try ensure(try digest(dest)==local,"icloud changed · retry")}
            try bytes.write(to:dest,options:local==nil ? .withoutOverwriting:.atomic)
            try ensure(try digest(dest)==hash,"backup verification failed")
        }
        try ensure(!failed,"incomplete disk scan")
        try current()
        for path in old.keys where next[path]==nil {changes.append("removed on op-1 · "+path)}
        if apply {try JSONEncoder().encode(next).write(to:indexURL,options:.atomic)}
        return changes.sorted()
    }


    // Conservative bounds from HK factory presets. Preserve selectors, records and packed fields.
    static func parameterRanges(_ obj:Obj)->[[Int]] {
        let bounds:[String:[[Int]]]=["fx/delay": [[4173, 10419], [10529, 28597], [4915, 13107], [13906, 23336]],
            "fx/grid": [[3640, 9380], [5066, 12511], [16347, 22256], [17219, 22402]],
            "fx/punch": [[6845, 10365], [5663, 25484], [11693, 19347], [21248, 28927]],
            "fx/phone": [[10725, 18041], [3341, 3699], [3408, 5904], [12288, 15360]],
            "fx/spring": [[5875, 14938], [11878, 15795], [6554, 13107], [11676, 18898]],
            "fx/filter": [[3680, 13082], [4915, 14746], [4506, 13517], [22937, 27852]],
            "fx/nitro": [[1830, 4774], [-4096, 12493], [6193, 16514], [11712, 13606]],
            "fx/cwo": [[6758, 20274], [11622, 23244], [9830, 22937], [13107, 19660]],
            "lfo/tremolo": [[7794, 24311], [13107, 16384], [1909, 7052], [13107, 19660]],
            "lfo/value": [[2555, 7666], [6553, 26214], [4096, 7168], [6758, 11059]],
            "lfo/element": [[1024, 1024], [16944, 22219], [1024, 1024], [1024, 5120]],
            "lfo/random": [[16895, 29593], [16931, 21869], [2936, 3560], [15200, 17688]]]
        guard let kind=obj["kind"] as? String,let type=obj["type"] as? String else{return []}
        if kind=="lfo",type=="spell"{return [[],[],[0,7],[0,31],[0,7],[-100,100],[0,1023],[]]}
        if kind=="fx",["bubbler","delayed","grip","infekt fx","plate","hall"].contains(type){
            return [[64,14528],[0,24576],[0,22528],[8192,32767]]
        }
        return bounds[kind+"/"+type] ?? []
    }
    private func saveParameters(_ root:URL,_ req:Obj)throws->String {
        guard let path=req["path"] as? String,let original=req["original"] as? String,let words=req["words"] as? [Int],words.count==8 else{throw Problem("invalid parameters")}
        let parts=path.components(separatedBy:"/")
        try ensure(parts.count==3 && ["fx","lfo"].contains(parts[0]) && !parts.contains(where:{$0.isEmpty || $0.hasPrefix(".")}) && path.lowercased().hasSuffix(".json"),"invalid preset path")
        let url=root.appendingPathComponent(path)
        try safe(url,root)
        let meta=try url.resourceValues(forKeys:[.isRegularFileKey,.fileSizeKey])
        try ensure(meta.isRegularFile==true && (meta.fileSize ?? 0)<=32768,"invalid preset file")
        let before=try Data(contentsOf:url)
        try ensure(before==Data(original.utf8),"preset changed · revert and reopen")
        guard var obj=try JSONSerialization.jsonObject(with:before) as? Obj,obj["kind"] as? String==parts[0],let old=obj["words"] as? [Int],old.count==8 else{throw Problem("invalid preset")}
        let bounds=Self.parameterRanges(obj)
        for i in 0..<8 where old[i] != words[i] {
            try ensure(i<bounds.count && bounds[i].count==2 && (bounds[i][0]...bounds[i][1]).contains(words[i]),"parameter outside supported range")
            if i==6 {try ensure(((words[i]>>5)&15)<12,"invalid division")}
        }
        if words==old{return original}
        obj["words"]=words
        let data=try JSONSerialization.data(withJSONObject:obj,options:[.sortedKeys,.withoutEscapingSlashes])
        _=try archive(root,[url],"Before preset edit")
        guard try Data(contentsOf:url)==before else{throw Problem("preset changed · revert and reopen")}
        try data.write(to:url,options:.atomic)
        guard try Data(contentsOf:url)==data else{throw Problem("preset verification failed")}
        return String(decoding:data,as:UTF8.self)
    }

    // Offer only paired AppleDouble metadata, never an actual instrument preset.
    private func synthMetadata(_ root:URL)throws->[String:String] {
        var result=[String:String]()
        let synth=root.appendingPathComponent("synth")
        try safe(synth,root)
        for folder in try fm.contentsOfDirectory(at:synth,includingPropertiesForKeys:nil,options:.skipsHiddenFiles) {
            guard (try? folder.resourceValues(forKeys:[.isDirectoryKey,.isSymbolicLinkKey])).map({$0.isDirectory==true && $0.isSymbolicLink != true})==true else{continue}
            // Finder and URL enumeration can coalesce AppleDouble files with their companions.
            for name in try fm.contentsOfDirectory(atPath:folder.path) where !name.hasPrefix(".") && name.lowercased().hasSuffix(".aif") {
                let pair=folder.appendingPathComponent(name),file=folder.appendingPathComponent("._"+name)
                guard let attrs=try? fm.attributesOfItem(atPath:file.path),attrs[.type] as? FileAttributeType == .typeRegular,
                      (attrs[.size] as? NSNumber)?.intValue==4096 else{continue}
                try safe(file,root);try safe(pair,root)
                guard let data=try? Data(contentsOf:file),data.starts(with:[0,5,22,7,0,2,0,0]),
                      let h=try? FileHandle(forReadingFrom:pair) else{continue}
                defer{try? h.close()}
                guard try h.read(upToCount:4)==Data("FORM".utf8) else{continue}
                result["synth/"+folder.lastPathComponent+"/"+file.lastPathComponent]=Data(SHA256.hash(data:data)).base64EncodedString()
            }
        }
        return result
    }
    private func cloudRequest(_ req:Obj,_ action:String)throws->Any {
        let v=drive().flatMap{$0.id.pid==2 ? $0:nil}
        let mount=v.map{String($0.key)} ?? ""
        if action=="poll"{return ["mounted":mount]}
        if action=="synthMetadata" {
            guard let v,req["mounted"] as? String==mount else{throw Problem("disk changed")}
            let files=try synthMetadata(v.url)
            guard let path=req["path"] as? String else{return files}
            guard let hash=files[path],hash==req["hash"] as? String else{throw Problem("metadata changed")}
            let file=v.url.appendingPathComponent(path)
            _=try archive(v.url,[file],"Before synth metadata cleanup")
            guard drive()?.key==v.key,try synthMetadata(v.url)[path]==hash else{throw Problem("disk changed")}
            try fm.removeItem(at:file)
            return true
        }
        if action=="ejectOriginal" {
            guard let v,req["mounted"] as? String==mount else{throw Problem("op-1 disk changed · check the connection")}
            return try Self.shared.work.sync {
                try ensure(self.drive()?.key==v.key,"op-1 disk changed · check the connection")
                try NSWorkspace.shared.unmountAndEjectDevice(at:v.url)
                Self.shared.clear()
                return true
            }
        }
        guard let root=mirror else{throw Problem("open icloud drive first")}
        if action=="saveDig",let name=req["name"] as? String,let raw=req["bytes"] as? String,raw.count<=85333336,let bytes=Data(base64Encoded:raw){
            return try saveDig(root,name,bytes)
        }
        if action=="saveParameters"{return try saveParameters(root,req)}
        if action=="restoreMissing" {
            guard let v,req["mounted"] as? String==mount,let ids=req["ids"] as? [String],!ids.isEmpty,ids.count<=512 else{throw Problem("refresh the disk inventory")}
            return try reconcile(v.url,root,ids,restoreOnly:true){try ensure(self.drive()?.key==v.key,"disk changed · reconnect")}
        }
        if action=="autoFiles" {
            guard let v,req["mounted"] as? String==mount else {throw Problem("disk changed · reconnect original op-1")}
            let changes=try reconcile(v.url,root,nil,automatic:true,initial:req["initial"] as? Bool==true){try ensure(self.drive()?.key==v.key,"disk changed · reconnect")}
            if req["inventory"] as? Bool==true{return ["changes":changes,"matched":matchedPresets] as Obj}
            return changes
        }
        if action=="exportPresets" {
            guard let paths=req["paths"] as? [String],!paths.isEmpty,paths.count<=2048 else{throw Problem("select up to 2048 presets")}
            let out=try archive(root,[],"Preset selection")
            for path in paths {
                let parts=path.components(separatedBy:"/")
                let src=root.appendingPathComponent(path),dst=out.appendingPathComponent(path)
                let ext=src.pathExtension.lowercased()
                let json=["fx","lfo","seq"].contains(parts[0]) && ext=="json"
                try ensure(!parts.contains(where:{$0.isEmpty || $0.hasPrefix(".")}) && (json || ["wav","aif","aiff","aifc"].contains(ext)),"invalid preset")
                try safe(src,root);try safe(dst,out)
                let meta=try src.resourceValues(forKeys:[.isRegularFileKey,.fileSizeKey])
                try ensure(meta.isRegularFile==true && (meta.fileSize ?? 0)<=134217728,"invalid preset size")
                try fm.createDirectory(at:dst.deletingLastPathComponent(),withIntermediateDirectories:true)
                let data=try Data(contentsOf:src)
                try data.write(to:dst,options:.withoutOverwriting)
                try ensure(try Data(contentsOf:dst)==data,"export verification failed")
            }
            DispatchQueue.main.async{NSWorkspace.shared.activateFileViewerSelecting([out])}
            return paths.count
        }
        if action=="moveSound" {
            guard let path=req["path"] as? String,let folder=req["folder"] as? String,Self.valid(folder,limit:24) else{throw Problem("check folder name")}
            let parts=path.components(separatedBy:"/")
            try ensure(parts.count==3 && ["drum","synth"].contains(parts[0]) && !parts.contains(where:{$0.hasPrefix(".") || $0.isEmpty}) && ["aif","aiff"].contains((path as NSString).pathExtension.lowercased()),"select a saved kit or sampler preset")
            let src=root.appendingPathComponent(path),dest=root.appendingPathComponent(parts[0]+"/"+folder+"/"+parts[2])
            try safe(src,root);try safe(dest,root)
            try ensure(!fm.fileExists(atPath:dest.path),"name already taken")
            if parts[0]=="synth"{try ensure(try isSampler(src),"choose a sampler preset")}
            try fm.createDirectory(at:dest.deletingLastPathComponent(),withIntermediateDirectories:true)
            try moveTracked(src,dest,root)
            return true
        }
        if action=="sequenceCloud"{return ["files":try sequenceIndex(root)]}
        let dir=root.appendingPathComponent("library")
        try safe(dir,root)
        if action=="scan" || action=="cloudBackup" {
            for path in ["library"]+types.map({"library/"+$0}){
                let u=root.appendingPathComponent(path)
                try safe(u,root)
                try fm.createDirectory(at:u,withIntermediateDirectories:true)
            }
            let backup=action=="cloudBackup"
            if backup {try ensure(!mount.isEmpty && req["mounted"] as? String==mount,"disk changed · check again")}
            var changes=[String](),warning=""
            if let v,backup {
                do {
                    changes=try compareLibrary(v.url,root,backup){try ensure(self.drive()?.key==v.key,"disk changed")}
                } catch {if backup {throw error};warning=error.localizedDescription}
            }
            if backup{return changes}
            var snap=try scan(root,libraryOnly:true,includeDigs:true)
            snap["mounted"]=mount;snap["changes"]=changes;snap["warning"]=warning
            return snap
        }
        if action=="reveal"{DispatchQueue.main.async{NSWorkspace.shared.open(dir)};return true}
        if action=="hashes"{return try readMedia(req,root,0)}
        return try libraryAction(req,action,root,0){try self.safe(dir,root)}
    }
    // Only inspect the four Hundekraft sequence folders. The drive is read-only here.
    private func sequenceIndex(_ root:URL)throws->[Obj] {
        var rows=[Obj]()
        for side in ["drum","synth"] {
            for engine in ["finger","endless"] {
                let folder="seq/"+side+"/"+engine
                let dir=root.appendingPathComponent(folder)
                guard fm.fileExists(atPath:dir.path) else{continue}
                try safe(dir,root)
                let keys:Set<URLResourceKey>=[.isSymbolicLinkKey,.isRegularFileKey,.fileSizeKey,.contentModificationDateKey]
                for file in try fm.contentsOfDirectory(at:dir,includingPropertiesForKeys:Array(keys),options:.skipsHiddenFiles) where file.pathExtension.lowercased()=="json" {
                    let m=try file.resourceValues(forKeys:keys)
                    guard m.isSymbolicLink==false,m.isRegularFile==true else{continue}
                    rows.append(["path":folder+"/"+file.lastPathComponent,"folder":folder,"name":file.lastPathComponent,"date":m.contentModificationDate?.timeIntervalSince1970 ?? 0,"size":m.fileSize ?? 0])
                }
            }
        }
        return rows
    }
    private func sequenceDisk(_ req:Obj)throws->Any {
        guard let v=drive(),v.id.pid==2 else{ return ["files":[Obj](),"mounted":""] as Obj }
        let rows=try sequenceIndex(v.url)
        if let path=req["path"] as? String {
            guard req["mounted"] as? String==String(v.key),let row=rows.first(where:{$0["path"] as? String==path}),
                  let size=row["size"] as? Int,size<=32768 else {throw Problem("disk changed or invalid sequence")}
            let url=v.url.appendingPathComponent(path)
            try safe(url,v.url)
            let data=try Data(contentsOf:url)
            try ensure(data.count==size && drive()?.key==v.key,"disk changed · reload sequence")
            return String(decoding:data,as:UTF8.self)
        }
        return ["files":rows,"mounted":String(v.key)] as Obj
    }
    private func perform(_ req:Obj)throws -> Any {
        let action=req["diskMedia"] as? String ?? ""
        let store=Sessions(),sid=req["session"] as? String ?? ""
        if action=="sequenceDisk"{return try sequenceDisk(req)}
        if action=="devicePresets"{return try devicePresets(req)}
        if action=="sessions"{return store.list()}
        if action=="projectDetails"{return try store.projectDetails(sid)}
        if action=="projectPreview"{return try store.preview(sid,separate:req["separate"] as? Bool == true)}
        if action=="projectSave"{
            guard let v=drive(),v.id.pid==2,let mounted=req["mounted"] as? String,mounted==String(v.key) else{throw Problem("disk changed · reconnect original op-1 in disk mode")}
            let prior=sid.isEmpty ? nil:sid
            let name=(req["name"] as? String ?? "").trimmingCharacters(in:.whitespacesAndNewlines)
            let bpm=req["bpm"] as? Int ?? 0
            try ensure(!name.isEmpty && name.count<=60 && (bpm==0 || (20...300).contains(bpm)),"check project name and bpm")
            return try store.backup(v.url,name,previous:prior,bpm:bpm){
                try ensure(self.drive()?.key==v.key,"disk disconnected")
            }
        }
        if action=="sessionPlugins"{
            let base=try store.verify(sid)
            let files=try store.manifest(sid)["files"] as! [String:String]
            var result=[Obj](),size=0
            for path in files.keys.sorted() where path.lowercased().hasPrefix("plugins/") && path.lowercased().hasSuffix(".knl") && path.split(separator:"/").count==2{
                let url=try store.checked(base,path)
                let data=try Data(contentsOf:url,options:.mappedIfSafe)
                size+=data.count
                try ensure(size<=16777216 && result.count<128 && hashData(data)==files[path],"session plugins too large or changed")
                result.append(["name":url.lastPathComponent,"data":data.base64EncodedString()])
            }
            return result
        }
        if action=="restoreMac"{
            let dest=try store.restore(sid)
            DispatchQueue.main.async{NSWorkspace.shared.open(dest)}
            return true
        }
        if action=="openSession"{
            let source=try store.verify(sid)
            var result=try scan(source)
            result["projectName"]=try store.manifest(sid)["name"]
            localDisk=source;result["local"]=sid;return result
        }
        if action=="saveWav",let raw=req["bytes"] as? String,raw.count<90000000,let bytes=Data(base64Encoded:raw),bytes.count>44,bytes.prefix(4)==Data("RIFF".utf8){
            let dir=try archive(fm.temporaryDirectory,[],"render")
            let file=dir.appendingPathComponent("edit.wav")
            try bytes.write(to:file,options:.withoutOverwriting)
            DispatchQueue.main.async{NSWorkspace.shared.activateFileViewerSelecting([file])}
            return true
        }
        if self === Self.cloud {return try cloudRequest(req,action)}
        if let base=localDisk,action != "scan" && action != "poll" {
            try ensure(["pcm","peaks","export","clip","stems","hashes"].contains(action),"local backup is read only")
            return try readMedia(req,base,0)
        }
        guard let v=drive() else{clear();if action=="scan" || action=="poll"{return [:] as Obj};throw Problem("op-1 disconnected")}
        let root=v.url
        if action=="poll" {return ["mounted":String(v.key)]}
        if action=="scan" {
            var data=try scan(root)
            key=v.key;data["mounted"]=String(v.key);return data
        }
        try ensure(key==v.key && tracks.count==4,"disk changed. refresh first.")
        func current()throws {try ensure(drive()?.key==v.key,"disk disconnected")}
        func reveal(_ url:URL){DispatchQueue.main.async{NSWorkspace.shared.activateFileViewerSelecting([url])}}
        if action=="snapshot"{
            return try store.backup(root,req["name"] as? String ?? "session",current)
        }
        if action=="syncPlan" || action=="syncApply" {
            return try sync(sid,action=="syncApply",v,req["approved"] as? [String] ?? [])
        }
        if action=="stems" || action=="hashes"{return try readMedia(req,root,v.key)}
        if action=="eject" {try NSWorkspace.shared.unmountAndEjectDevice(at:root);clear();return true}
        if action=="backup" {
            var files=tracks.compactMap{items[$0]?.url}
            let db=root.appendingPathComponent("tape.db")
            if fm.fileExists(atPath:db.path){files.append(db)}
            let dir=try archive(root,files,"tape")
            reveal(dir);return true
        }
        return try libraryAction(req,action,root,v.key,current)
    }
    private func libraryAction(_ req:Obj,_ action:String,_ root:URL,_ mount:UInt64,_ current:()throws->Void)throws->Any {
        if action=="drop" || action=="folder" {
            guard let folder=req["folder"] as? String,folders.contains(folder),folder != "loops" else{throw Problem("choose a library folder")}
            let dir=root.appendingPathComponent("library/"+folder,isDirectory:true)
            try safe(dir,root)
            let name=req["name"] as? String ?? ""
            if action=="folder" {
                try ensure((folder=="files" || folder.hasPrefix("files/")) && Self.valid(name) && folder.split(separator:"/").count<=23 && folder.utf8.count+name.utf8.count<99,"invalid folder name or depth")
                try current()
                try fm.createDirectory(at:dir.appendingPathComponent(name),withIntermediateDirectories:false)
                return true
            }
            guard let b64=req["bytes"] as? String,b64.count<=90_000_000,let bytes=Data(base64Encoded:b64) else{throw Problem("audio file too large")}
            try receive(bytes,name,dir,root,current)
            return true
        }
        guard let id=req["id"] as? String,let f=items[id] else{throw Problem("select a file again")}
        try safe(f.url,root);try f.check()
        if ["peaks","pcm","clip","export"].contains(action){return try readMedia(req,root,mount)}
        try ensure(types.contains(f.group) && (["rename","delete"].contains(action) || (action=="moveAudio" && self === Self.cloud)),"tape is read only")
        let dir=try archive(root,[f.url],"before "+action)
        try current();try safe(f.url,root);try f.check()
        try ensure(fm.contentsEqual(atPath:f.url.path,andPath:dir.appendingPathComponent(f.url.lastPathComponent).path),"file changed since backup")
        if action=="moveAudio" {
            guard let folder=req["folder"] as? String,folders.contains(folder),folder != "loops",f.group != "loops" else{throw Problem("choose an audio folder")}
            let dest=root.appendingPathComponent("library/"+folder+"/"+f.url.lastPathComponent)
            try safe(dest,root)
            try ensure(!fm.fileExists(atPath:dest.path) && (folder != "clips" || Self.valid(f.url.deletingPathExtension().lastPathComponent,limit:14)),"name taken or too long for clips")
            try moveTracked(f.url,dest,root)
        }
        else if action=="delete" {if self === Self.cloud {try moveTracked(f.url,nil,root)}else{try fm.removeItem(at:f.url)}}
        else {
            let name=req["name"] as? String ?? ""
            try ensure(Self.valid(name,limit:["clips","loops"].contains(f.group) ? 14:42),"use a short file name")
            let to=f.url.deletingLastPathComponent().appendingPathComponent(name).appendingPathExtension(f.url.pathExtension)
            try safe(to,root)
            try ensure(!fm.fileExists(atPath:to.path),"name already taken")
            if self === Self.cloud {try moveTracked(f.url,to,root)}else{try fm.moveItem(at:f.url,to:to)}
        }
        items[id]=nil;return true
    }
    private func readMedia(_ req:Obj,_ root:URL,_ mount:UInt64)throws->Any{
        let action=req["diskMedia"] as? String ?? ""
        func reveal(_ url:URL){DispatchQueue.main.async{NSWorkspace.shared.activateFileViewerSelecting([url])}}
        if action=="hashes"{
            var result=[String:String]()
            for (id,f) in items where f.group != "tape"{
                try safe(f.url,root);try f.check()
                result[id]=hashData(try Data(contentsOf:f.url))
            }
            return result
        }
        if action=="stems" {
            let dir=try archive(root,[],"stems")
            let stems=tracks.compactMap{items[$0]}
            try ensure(stems.count==4 && Set(stems.map{$0.frames}).count==1,"track lengths differ")
            for (i,f) in stems.enumerated(){
                try safe(f.url,root);try f.check()
                try exportClip(f,0,f.frames,dir.appendingPathComponent("track_\(i+1).wav"))
            }
            if req["quiet"] as? Bool==true{return ["folder":dir.path,"tracks":4] as Obj};reveal(dir);return true
        }
        guard let id=req["id"] as? String,let f=items[id] else{throw Problem("select audio again")}
        try safe(f.url,root);try f.check()
        if action=="peaks" {
            guard let lane=tracks.firstIndex(of:id),f.group=="tape" else{throw Problem("select a tape track")}
            if waves[id]==nil {
                waves[id]=TapePeaks(f,lane:lane,clips:index?.clips,mount:mount,folder:mount==0 ? nil:TapePeaks.folder(),force:req["force"] as? Bool==true)
            }
            return try waves[id]!.step()
        }
        if action=="pcm" {return try f.pcm(req["start"] as? Int ?? -1,req["count"] as? Int ?? 0).base64EncodedString()}
        if action=="export" {reveal(try archive(root,[f.url],"export"));return true}
        if action=="clip",let i=req["clip"] as? Int,let clips=index?.clips,clips.indices.contains(i),tracks[clips[i][1]]==id {
            let c=clips[i],dir=try archive(root,[],"clip")
            let url=dir.appendingPathComponent("track_\(c[1]+1)_clip_\(c[0]).wav")
            try exportClip(f,c[2],c[3],url)
            reveal(url);return true
        }
        throw Problem("unknown file request")
    }
    private func receive(_ bytes:Data,_ name:String,_ dir:URL,_ root:URL,_ current:()throws->Void)throws {
        try safe(dir,root)
        let ext=(name as NSString).pathExtension.lowercased(),stem=(name as NSString).deletingPathExtension
        try ensure(Self.valid(stem,limit:dir.lastPathComponent=="clips" ? 14:42) && ["wav","aif","aiff"].contains(ext) && !name.contains("/") && dir.path.utf8.count-root.path.utf8.count+name.utf8.count<108,"choose wav or aiff with a shorter name")
        let temp=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString).appendingPathExtension(ext)
        defer{try? fm.removeItem(at:temp)}
        try bytes.write(to:temp,options:.withoutOverwriting)
        let f=try DiskAudio(temp,"files")
        let source=try AVAudioFile(forReading:temp)
        let fmt=source.fileFormat.streamDescription.pointee
        defer{withExtendedLifetime(source){}}
        try ensure(f.frames<=Int(f.rate)*90 && f.rate<=96000 && fmt.mFormatID==kAudioFormatLinearPCM && fmt.mFormatFlags & kAudioFormatFlagIsFloat==0 && [16,24,32].contains(fmt.mBitsPerChannel),"use integer pcm wav or aiff, 16–32 bit, 8–96 khz, up to 90 seconds")
        let to=dir.appendingPathComponent(name)
        try current();try safe(to,root)
        let names=try fm.contentsOfDirectory(atPath:dir.path)
        try ensure(!names.contains{($0 as NSString).deletingPathExtension.lowercased()==stem.lowercased()},"name already taken")
        try bytes.write(to:to,options:.withoutOverwriting)
        let verify=try Data(contentsOf:to)
        try ensure(verify==bytes,"import verification failed")
    }
    static func valid(_ s:String,limit:Int=14)->Bool {
        s.utf8.count<=limit && s.range(of:"^[a-zA-Z0-9_-][a-zA-Z0-9_. -]*$",options:.regularExpression) != nil && !s.hasSuffix(" ") && !s.hasSuffix(".")
    }
    func exportClip(_ f:DiskAudio,_ start:Int,_ stop:Int,_ url:URL)throws {
        let input=try AVAudioFile(forReading:f.url)
        let output=try AVAudioFile(forWriting:url,settings:[AVFormatIDKey:kAudioFormatLinearPCM,AVSampleRateKey:44100,AVNumberOfChannelsKey:1,AVLinearPCMBitDepthKey:16,AVLinearPCMIsFloatKey:false,AVLinearPCMIsBigEndianKey:false])
        guard let buf=AVAudioPCMBuffer(pcmFormat:input.processingFormat,frameCapacity:65536) else{throw Problem("audio buffer unavailable")}
        input.framePosition=Int64(start)
        var remaining=stop-start
        while remaining>0 {
            try input.read(into:buf,frameCount:AVAudioFrameCount(min(remaining,65536)))
            try ensure(buf.frameLength>0,"incomplete clip")
            try output.write(from:buf);remaining-=Int(buf.frameLength)
        }
    }
    func handle(_ req:Obj,cloudRoot:URL?=nil,_ reply:@escaping (Any?,String?)->Void){
        work.async {
            do{if let cloudRoot {self.mirror=cloudRoot};let result=try self.perform(req);DispatchQueue.main.async{reply(result,nil)}}
            catch{DispatchQueue.main.async{reply(nil,error.localizedDescription)}}
        }
    }
}

extension DiskMedia {
    static func fixtureTest()throws {
        let root=fm.temporaryDirectory.resolvingSymlinksInPath().appendingPathComponent(UUID().uuidString)
        defer{try? fm.removeItem(at:root)}
        for path in ["tape","library/loops","library/files/sub"]{
            try fm.createDirectory(at:root.appendingPathComponent(path),withIntermediateDirectories:true)
        }
        try DiskMedia().testSync(root)
        func be(_ n:UInt32)->Data {withUnsafeBytes(of:n.bigEndian){Data($0)}}
        let n:UInt32=8192
        var a=Data("FORM".utf8)+be(78+n*2)+Data("AIFCFVER".utf8)+be(4)+be(0xa2805140)
        a+=Data("COMM".utf8)+be(24)+Data([0,1])+be(n)+Data([0,16,64,14,172,68,0,0,0,0,0,0])
        a+=Data("sowt".utf8)+Data([0,0])+Data("SSND".utf8)+be(n*2+8)+Data(count:8)
        a+=Data([0,32])+Data(count:Int(n*2)-2)
        a.replaceSubrange(4..<8,with:be(UInt32(a.count-8)))
        for i in 1...4 {try a.write(to:root.appendingPathComponent("tape/track_\(i).aif"))}
        var loop=Data("LOP1".utf8)+Data([1,16,0,0])+Data(count:4140-8+4097*8+4)
        loop[4140+4096*8+1]=32
        try loop.write(to:root.appendingPathComponent("library/loops/test.loop"))
        var db:OpaquePointer?
        let file=root.appendingPathComponent("tape.db")
        try ensure(sqlite3_open(file.path,&db)==SQLITE_OK,"fixture database")
        sqlite3_exec(db,"create table clips(id,ch,start,stop);insert into clips values(3,0,0,2048);create table tape(loop,loop_in,loop_out,pos,track);insert into tape values(1,0,2048,0,0)",nil,nil,nil)
        sqlite3_close(db)
        let disk=DiskMedia(),snap=try disk.scan(root)
        let seq=root.appendingPathComponent("seq/drum/finger")
        try fm.createDirectory(at:seq,withIntermediateDirectories:true)
        try Data("{}".utf8).write(to:seq.appendingPathComponent("kit.json"))
        try fm.createSymbolicLink(at:seq.appendingPathComponent("alias.json"),withDestinationURL:file)
        let indexed=try disk.sequenceIndex(root)
        try ensure(indexed.count==1 && indexed.first?["path"] as? String=="seq/drum/finger/kit.json","disk sequence listing")
        try fm.removeItem(at:root.appendingPathComponent("seq"))
        let cloud=root.appendingPathComponent("cloud")
        try fm.createDirectory(at:cloud.appendingPathComponent("library"),withIntermediateDirectories:true)
        let firstCopy=try disk.compareLibrary(root,cloud,true){}
        let cloudCopy=cloud.appendingPathComponent("library/loops/test.loop")
        try ensure(firstCopy.count==1 && fm.contentsEqual(atPath:cloudCopy.path,andPath:root.appendingPathComponent("library/loops/test.loop").path),"library mirror "+String(describing:firstCopy)+" "+String(describing:fm.subpaths(atPath:cloud.path)))
        let offline=DiskMedia()
        let view=try offline.scan(cloud,libraryOnly:true)
        try ensure((view["rows"] as? [Obj])?.count==1,"offline scan")
        try Data([1]).write(to:cloudCopy)
        try Data([2]).write(to:root.appendingPathComponent("library/loops/test.loop"))
        let conflicts=try disk.compareLibrary(root,cloud,true){}
        try ensure(conflicts.first?.hasPrefix("conflict")==true && (try? Data(contentsOf:cloudCopy))==Data([1]),"offline edit protected")
        try loop.write(to:root.appendingPathComponent("library/loops/test.loop"))
        try fm.removeItem(at:cloud)
        let synth=root.appendingPathComponent("synth/speak"),out=root.appendingPathComponent("test-export")
        try fm.createDirectory(at:synth,withIntermediateDirectories:true)
        try a.write(to:synth.appendingPathComponent("clean voice.aif"))
        try a.write(to:synth.appendingPathComponent("._clean voice.aif"))
        try fm.createSymbolicLink(at:synth.appendingPathComponent("alias.aif"),withDestinationURL:file)
        let kit=root.appendingPathComponent("drum/kits")
        try fm.createDirectory(at:kit,withIntermediateDirectories:true)
        try a.write(to:kit.appendingPathComponent("test.aif"))
        let drumFiles=try disk.synthFiles(root,drum:true)
        try ensure(drumFiles.count==1 && drumFiles["kits/test.aif"] != nil,"kit folders")
        let sampler=kit.appendingPathComponent("test.aif")
        let json=Data("op-1{\"type\":\"sampler\"}".utf8)
        try (Data("FORM0000AIFCAPPL".utf8)+Data([0,0,0,UInt8(json.count)])+json).write(to:sampler)
        let recognised=try disk.isSampler(sampler)
        try ensure(recognised,"sampler patch")
        let presets=try disk.synthFiles(root)
        try ensure(presets.count==1 && presets["speak/clean voice.aif"] != nil,"preset inventory")
        try disk.copyPresets(Array(presets.values),root,out){}
        let savedPreset=try Data(contentsOf:out.appendingPathComponent("speak/clean voice.aif"))
        try ensure(savedPreset==a,"preset backup")
        var refused=false
        do{try disk.copyPresets(Array(presets.values),root,out){}}catch{refused=true}
        try ensure(refused,"preset overwrite protection")
        let original=synth.appendingPathComponent("clean voice.aif"),renamed=synth.appendingPathComponent("new voice.aif")
        let hash=Self.presetHash(a),temp=root.appendingPathComponent("edits")
        for (i,name) in ["../escape","clean voice","new voice"].enumerated(){
            var blocked=false
            do{try disk.editPreset(original,root,temp.appendingPathComponent(String(i)),name,i==2 ? "stale":hash){}}catch{blocked=true}
            try ensure(blocked && fm.fileExists(atPath:original.path),"unsafe preset rename")
        }
        try disk.editPreset(original,root,temp.appendingPathComponent("rename"),"new voice",hash){}
        try ensure(fm.fileExists(atPath:renamed.path),"rename preset")
        try disk.editPreset(renamed,root,temp.appendingPathComponent("delete"),nil,hash){}
        let recovered=try Data(contentsOf:temp.appendingPathComponent("delete/speak/new voice.aif"))
        try ensure(recovered==a && !fm.fileExists(atPath:renamed.path),"delete with verified backup")
        try fm.removeItem(at:temp)
        try fm.removeItem(at:root.appendingPathComponent("synth"))
        try fm.removeItem(at:out)
        try ensure(snap["indexed"] as? Bool==true && disk.index?.clips==[[3,0,0,2048]] && disk.index?.markers.first==1,"tape.db")
        let f=disk.items[disk.tracks[0]]!
        try f.check()
        let signal=try f.pcm(0,2)
        try ensure(signal==Data([0,32,0,0]),"sowt playback")
        func peaks(_ mount:UInt64,_ ranges:[[Int]]?,_ force:Bool=false)->TapePeaks{
            TapePeaks(f,lane:0,clips:ranges,mount:mount,folder:root,force:force)
        }
        let first=peaks(1,disk.index?.clips),packet=try first.step()
        let peakBytes=Data(base64Encoded:packet["peaks"] as! String)!
        try ensure(first.framesRead==2048 && peakBytes.count==16 && peakBytes[1]==31,"indexed peak read")
        let hot=peaks(1,disk.index?.clips),cached=try hot.step()
        try ensure(hot.framesRead==0 && cached["done"] as? Bool==true,"warm cache")
        let fresh=peaks(2,disk.index?.clips),hint=try fresh.step()
        try ensure(hint["done"] as? Bool==false && fresh.framesRead==0,"remount preview")
        _=try fresh.step()
        try ensure(fresh.framesRead==2048,"remount validated")
        let forced=peaks(2,disk.index?.clips,true);_=try forced.step()
        try ensure(forced.framesRead==2048,"forced refresh")
        let edited=peaks(2,[[2,0,256,512],[3,0,768,1024]])
        _=try edited.step();_=try edited.step()
        try ensure(edited.framesRead==512,"updated layout skips gaps")
        let raw=peaks(2,nil);_=try raw.step()
        try ensure(raw.framesRead==f.frames,"raw tape fallback")
        print("Tape peaks, sparse reads, disk cache and remount verification OK")
        let mixed=try disk.items.values.first{$0.loop}?.pcm(4095,2)
        try ensure(mixed==Data([0,0,0,16]),"loop boundary")
        let wav=root.appendingPathComponent("library/files/sub/clip.wav")
        try disk.exportClip(f,0,2048,wav)
        let audio=try DiskAudio(wav,"files")
        try ensure(audio.frames==2048,"clip export")
        let digRoot=root.appendingPathComponent("digTest")
        try fm.createDirectory(at:digRoot,withIntermediateDirectories:false)
        let digBytes=try Data(contentsOf:wav)
        for _ in 0..<2 {try ensure(try disk.saveDig(digRoot,"léopard.wav",digBytes)=="léopard.wav","dig reuse")}
        var variant=digBytes
        variant[variant.count-1] ^= 1
        try ensure(try disk.saveDig(digRoot,"léopard.wav",variant)=="léopard 2.wav","dig collision")
        try ensure((try? disk.saveDig(digRoot,"../escape.wav",digBytes))==nil,"dig traversal")
        let digRows=try DiskMedia().scan(digRoot,libraryOnly:true,includeDigs:true)["rows"] as? [Obj]
        try ensure(digRows?.count==2 && digRows?.first?["group"] as? String=="digs","shared digs")
        try fm.removeItem(at:digRoot)
        try fm.removeItem(at:file)
        _=try disk.scan(root)
        try ensure(disk.folders.contains("files/sub"),"nested folder scan")
        let target=wav.deletingLastPathComponent(),bytes=try Data(contentsOf:wav)
        try disk.receive(bytes,"copy.wav",target,root,{})
        for invalid in ["copy.wav","../escape.wav","x/y.wav"] {
            do {try disk.receive(bytes,invalid,target,root,{});throw Problem("unsafe write allowed")}
            catch let error as Problem where error.text != "unsafe write allowed" {}
        }
        try ensure(disk.items.count==6 && disk.index==nil && !valid("../tape") && !valid("hello/world"),"safe fallback")
        let base=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer{try? fm.removeItem(at:base)}
        let sessions=Sessions(base)
        let row=try sessions.backup(root,"test"){}
        let sid=row["id"] as! String
        let local=try sessions.verify(sid)
        let snapLocal=try DiskMedia().scan(local)
        try ensure((snapLocal["rows"] as? [Obj])?.count==7,"offline library")
        let next=try sessions.backup(root,"test",previous:sid,bpm:112){}
        let nextID=next["id"] as! String
        try ensure(next["project"] as? String==sid && next["bpm"] as? Int==112,"project version")
        let details=try sessions.projectDetails(nextID)
        let separate=try sessions.preview(nextID,separate:true)
        let parts=separate["channels"] as? [String] ?? []
        try ensure(parts.count==4 && parts.allSatisfy{!$0.isEmpty && Data(base64Encoded:$0) != nil},"four project tracks")
        let preview=try sessions.preview(nextID)
        try ensure(details["indexed"] as? Bool==false && (preview["pcm"] as? String)?.isEmpty==false,"project playback")
        try Data([1]).write(to:local.appendingPathComponent("tape/track_1.aif"))
        _=try sessions.verify(nextID)
        print("Project versions, independent copies and offline preview OK")
        try ensure((try? sessions.verify(sid))==nil,"session damage")
        print("Disk mode, tape index, clip export, library and loops OK")
    }
}

// Native file promises let Finder choose the destination before any USB read.
final class AudioDrag:NSObject,NSDraggingSource,NSFilePromiseProviderDelegate {
    static let shared=AudioDrag()
    private var mouse:NSEvent?
    private var monitor:Any?
    private let queue:OperationQueue={let q=OperationQueue();q.maxConcurrentOperationCount=1;return q}()
    func watch(_ view:NSView){
        monitor=NSEvent.addLocalMonitorForEvents(matching:[.leftMouseDown,.leftMouseDragged,.leftMouseUp]){[weak view] event in
            self.mouse=event.window===view?.window && event.type == .leftMouseDragged ? event:nil
            return event
        }
    }
    func begin(_ req:Obj,_ view:NSView)throws{
        guard let event=mouse,event.window===view.window,NSEvent.pressedMouseButtons&1==1,
              let name=req["name"] as? String,!name.hasPrefix("."),!name.contains("/"),!name.contains(":"),
              ["wav","aif","aiff","aifc","loop"].contains((name as NSString).pathExtension.lowercased()) else{throw Problem("drag the file again")}
        mouse=nil
        let type=UTType(filenameExtension:(name as NSString).pathExtension) ?? .data
        let provider=NSFilePromiseProvider(fileType:type.identifier,delegate:self)
        provider.userInfo=req
        let item=NSDraggingItem(pasteboardWriter:provider)
        let point=view.convert(event.locationInWindow,from:nil)
        item.setDraggingFrame(NSRect(x:point.x-16,y:point.y-16,width:32,height:32),contents:NSWorkspace.shared.icon(for:type))
        view.beginDraggingSession(with:[item],event:event,source:self)
    }
    func draggingSession(_ session:NSDraggingSession,sourceOperationMaskFor context:NSDraggingContext)->NSDragOperation {context == .outsideApplication ? .copy:[]}
    func filePromiseProvider(_ provider:NSFilePromiseProvider,fileNameForType fileType:String)->String{(provider.userInfo as? Obj)?["name"] as? String ?? "audio.wav"}
    func operationQueue(for provider:NSFilePromiseProvider)->OperationQueue{queue}
    func filePromiseProvider(_ provider:NSFilePromiseProvider,writePromiseTo url:URL,completionHandler finish:@escaping(Error?)->Void){
        guard let req=provider.userInfo as? Obj else{return finish(Problem("missing audio"))}
        DiskMedia.shared.fulfil(req,url,finish)
    }
}

extension DiskMedia {
    func fulfil(_ req:Obj,_ to:URL,_ finish:@escaping(Error?)->Void){
        work.async{
            do{
                let dir=to.deletingLastPathComponent().resolvingSymlinksInPath()
                try ensure(!fm.fileExists(atPath:to.path) && !Volume.all().contains{dir.path==$0.url.path || dir.path.hasPrefix($0.url.path+"/")},"choose a new destination outside the op-1")
                if let demo=req["demoWav"] as? String {
                    guard demo.count<=26000000,let bytes=Data(base64Encoded:demo),bytes.prefix(4)==Data("RIFF".utf8),bytes.count>=44,bytes[8..<12]==Data("WAVE".utf8),to.pathExtension.lowercased()=="wav" else{throw Problem("invalid demo audio")}
                    try bytes.write(to:to,options:.withoutOverwriting)
                }else{
                    let device=self.drive()
                    guard let source=self.localDisk ?? (device?.key==self.key ? device?.url:nil),let id=req["id"] as? String,let f=self.items[id] else{throw Problem("disk changed")}
                    try self.safe(f.url,source);try f.check()
                    if f.group=="tape" {
                        guard let i=req["clip"] as? Int,let clips=self.index?.clips,clips.indices.contains(i),self.tracks[clips[i][1]]==id else{throw Problem("select a clip")}
                        let c=clips[i],tmp=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString+".wav")
                        defer{try? fm.removeItem(at:tmp)}
                        try self.exportClip(f,c[2],c[3],tmp)
                        try fm.copyItem(at:tmp,to:to)
                    }else{try fm.copyItem(at:f.url,to:to)}
                }
                finish(nil)
            }catch{finish(error)}
        }
    }
}

struct Sessions {
    let root:URL
    init(_ base:URL=Library().home){root=base.appendingPathComponent("Sessions",isDirectory:true)}
    func folder(_ id:String)throws->URL {
        try ensure(UUID(uuidString:id) != nil,"invalid session")
        let u=root.appendingPathComponent(id)
        try ensure(u.resolvingSymlinksInPath().path==u.standardizedFileURL.path,"unexpected session link")
        return u
    }
    func manifest(_ id:String)throws->Obj{
        let u=try folder(id)
        let m=try load(u.appendingPathComponent("index.json"))
        try ensure(m["id"] as? String==id && m["files"] is [String:String],"invalid session index")
        return m
    }
    func list()->[Obj] {
        (try? fm.contentsOfDirectory(atPath:root.path))?.compactMap{ id -> Obj? in
            guard var m=try? manifest(id) else{return nil}
            m["files"]=nil;return m
        }.sorted{($0["date"] as? String ?? "")>($1["date"] as? String ?? "")} ?? []
    }
    func checked(_ base:URL,_ path:String)throws->URL {
        let u=base.appendingPathComponent(path)
        try ensure(!path.isEmpty && !path.split(separator:"/",omittingEmptySubsequences:false).contains{["",".",".."].contains(String($0))} && u.resolvingSymlinksInPath().path==u.standardizedFileURL.path && u.standardizedFileURL.path.hasPrefix(base.standardizedFileURL.path+"/"),"invalid session path")
        return u
    }
    func verify(_ id:String)throws->URL {
        let base=try folder(id).appendingPathComponent("disk")
        let files=try manifest(id)["files"] as! [String:String]
        let names=Set(files.keys.map{$0.lowercased()})
        for n in 1...4 {try ensure(names.contains("tape/track_\(n).aif"),"missing track")}
        for (name,hash) in files {
            let url=try checked(base,name)
            let bytes=try Data(contentsOf:url,options:.mappedIfSafe)
            try ensure(hashData(bytes)==hash,"damaged session · "+name)
        }
        return base
    }
    func backup(_ disk:URL,_ label:String,previous:String?=nil,bpm:Int=0,_ check:()throws->Void)throws->Obj{
        let parent=try previous.map{try manifest($0)}
        let prior=parent?["files"] as? [String:String] ?? [:]
        let old=try previous.map{try folder($0).appendingPathComponent("disk")}
        var reused=0
        let id=UUID().uuidString,dir=try folder(id),base=dir.appendingPathComponent("disk")
        try fm.createDirectory(at:base,withIntermediateDirectories:true)
        var finished=false
        defer{if !finished{try? fm.removeItem(at:dir)}}
        var files=[String:String](),size=0,failed=false
        guard let iter=fm.enumerator(at:disk,includingPropertiesForKeys:[.isDirectoryKey,.isSymbolicLinkKey,.isRegularFileKey],options:[],errorHandler:{_,_ in failed=true;return false}) else{throw Problem("disk unreadable")}
        for case let u as URL in iter {
            let path=String(u.standardizedFileURL.path.dropFirst(disk.standardizedFileURL.path.count+1))
            if [".Trashes",".Spotlight-V100",".fseventsd",".TemporaryItems",".DS_Store"].contains(String(path.split(separator:"/").first ?? "")) || u.lastPathComponent.hasPrefix("._"){iter.skipDescendants();continue}
            let a=try u.resourceValues(forKeys:[.isDirectoryKey,.isRegularFileKey,.isSymbolicLinkKey])
            try ensure(a.isSymbolicLink != true,"unexpected symlink")
            let output=try checked(base,path)
            if a.isDirectory==true {try fm.createDirectory(at:output,withIntermediateDirectories:true);continue}
            try ensure(a.isRegularFile==true,"unexpected disk entry")
            let bytes=try Data(contentsOf:u)
            let digest=hashData(bytes)
            // Clone identical local files when possible. Never hard-link two versions.
            var cloned=false
            if let old=old,prior[path]==digest,let local=try? checked(old,path),
               clonefile(local.path,output.path,0)==0{
                if let data=try? Data(contentsOf:output,options:.mappedIfSafe),hashData(data)==digest {
                    cloned=true;reused+=bytes.count
                }else{try fm.removeItem(at:output)}
            }
            if !cloned{try bytes.write(to:output,options:.withoutOverwriting)}
            files[path]=digest;size+=bytes.count
        }
        try ensure(!failed,"incomplete disk read")
        try check()
        var row:Obj=["id":id,"date":ISO8601DateFormatter().string(from:Date()),"name":String(label.prefix(60)),"count":files.count,"bytes":size,"files":files]
        row["project"]=parent?["project"] as? String ?? previous ?? id
        row["parent"]=previous
        row["bpm"]=bpm
        row["reused"]=reused
        row["created"]=Date().timeIntervalSince1970
        try json(row).write(to:dir.appendingPathComponent("index.json"),options:.atomic)
        _=try verify(id);finished=true;row["files"]=nil;return row
    }
    func restore(_ id:String)throws->URL{
        let source=try verify(id)
        let base=fm.homeDirectoryForCurrentUser.appendingPathComponent("Music/Qennel/session "+UUID().uuidString)
        try ensure(!base.resolvingSymlinksInPath().path.hasPrefix("/Volumes/"),"use local music storage")
        try fm.createDirectory(at:base,withIntermediateDirectories:true)
        let files=try manifest(id)["files"] as! [String:String]
        for (path,hash) in files{
            let dest=try checked(base,path)
            try fm.createDirectory(at:dest.deletingLastPathComponent(),withIntermediateDirectories:true)
            try fm.copyItem(at:checked(source,path),to:dest)
            let copy=try Data(contentsOf:dest)
            try ensure(hashData(copy)==hash,"restore verification failed")
        }
        return base
    }
}
extension DiskMedia {
    func mcpMedia(_ op:String,_ id:String)throws->Any{
        let store=Sessions()
        switch op{
        case "list_audio_sessions":return store.list()
        case "verify_audio_session":_=try store.verify(id);return ["verified":true,"id":id]
        case "list_session_audio":
            let disk=try store.verify(id)
            return try scan(disk)
        case "list_device_audio","backup_audio_session":
            guard let v=drive() else{throw Problem("connect one original op-1 in disk mode")}
            let s=try scan(v.url)
            if op=="list_device_audio"{return s}
            return try store.backup(v.url,"mcp backup"){try ensure(self.drive()?.key==v.key,"disk changed")}
        default:throw Problem("unknown audio command")
        }
    }
    func sync(_ id:String,_ apply:Bool,_ v:Volume,_ approved:[String])throws->Obj {
        let store=Sessions(),base=try store.verify(id),hashes=try store.manifest(id)["files"] as! [String:String]
        var present=Set<String>(),names=Set<String>(),todo=[String](),conflicts=[String](),same=[String]()
        for f in items.values where f.group != "tape" {
            let bytes=try Data(contentsOf:f.url)
            present.insert(hashData(bytes))
            names.insert(String(f.url.deletingPathExtension().path.dropFirst(v.url.path.count+1)).lowercased())
        }
        for path in hashes.keys.sorted() where path.hasPrefix("library/") {
            let u=try store.checked(base,path),folder=String((path as NSString).deletingLastPathComponent.dropFirst(8))
            guard ["aif","aiff","wav","loop"].contains(u.pathExtension.lowercased()) else{continue}
            if present.contains(hashes[path]!){same.append(path);continue}
            let name=(path as NSString).deletingPathExtension.lowercased()
            if !folders.contains(folder) || names.contains(name) || folder=="loops" || !Self.valid(u.deletingPathExtension().lastPathComponent,limit:folder=="clips" ? 14:42){conflicts.append(path);continue}
            todo.append(path);names.insert(name);present.insert(hashes[path]!)
        }
        if apply{
            try ensure(todo==approved,"inventory changed · review sync again")
            for path in todo{
                let u=try store.checked(base,path),target=try store.checked(v.url,path)
                try receive(Data(contentsOf:u),u.lastPathComponent,target.deletingLastPathComponent(),v.url){try ensure(self.drive()?.key==v.key,"disk changed")}
            }
        }
        return ["missing":todo,"skipped":conflicts,"same":same]
    }
}

extension DiskMedia {
    func sessionTool(_ op:String,_ req:Obj)throws->Obj{
        let id=req["id"] as? String ?? ""
        let base=try Sessions().verify(id)
        let listing=try scan(base)
        if op=="export_audio_stems"{
            return try readMedia(["diskMedia":"stems","quiet":true],base,0) as! Obj
        }
        if op=="prepare_audio_samples"{
            guard let paths=req["paths"] as? [String],(1...24).contains(paths.count),
                  let rows=listing["rows"] as? [Obj] else{throw Problem("choose 1–24 session sounds")}
            var samples=[String](),total=0
            for path in paths{
                guard let row=rows.first(where:{$0["path"] as? String==path}),let key=row["id"] as? String,
                      let f=items[key],row["group"] as? String != "tape",!f.loop,f.rate==44100,f.frames>0 else{throw Problem("select 44.1 khz library samples from list_session_audio")}
                total+=f.frames
                try ensure(total<=44100*45,"trim the source samples to 45 s total before fitting")
                samples.append(try f.pcm(0,f.frames).base64EncodedString())
            }
            return ["samples":samples]
        }
        guard op=="audit_audio_clips",let index=index else{throw Problem("no readable tape index")}
        var matches=Set<String>(),report=[Obj](),bounded=0
        func digest(_ audio:DiskAudio,_ start:Int,_ count:Int)throws->String{
            var hash=SHA256()
            for offset in stride(from:0,to:count,by:262144){
                hash.update(data:try audio.pcm(start+offset,min(262144,count-offset)))
            }
            return hash.finalize().map{String(format:"%02x",$0)}.joined()
        }
        let clips=items.values.filter{$0.group=="clips" && $0.rate==44100}
        let lengths=Set(clips.map{$0.frames})
        for c in index.clips where lengths.contains(c[3]-c[2]){
            bounded+=c[3]-c[2]
            try ensure(bounded<=44100*3600,"tape index too large")
            matches.insert(try digest(items[tracks[c[1]]]!,c[2],c[3]-c[2]))
        }
        for f in clips{
            let hash=try digest(f,0,f.frames)
            report.append(["name":f.url.lastPathComponent,"bytes":f.size,"exactMonoMatch":matches.contains(hash),"pcmHash":hash])
        }
        return ["files":report.sorted{($0["bytes"] as? Int ?? 0)>($1["bytes"] as? Int ?? 0)},"scope":"44.1 kHz library clips vs indexed regions, mono PCM only. Edits and other projects are not tracked. No match does not imply unused.","skipped":listing["skipped"] ?? 0]
    }
}

extension DiskMedia {
    private func moveTracked(_ src:URL,_ dest:URL?,_ root:URL)throws {
        let journal=root.appendingPathComponent(".qennel-moves.json")
        try safe(journal,root)
        var moves=fm.fileExists(atPath:journal.path) ? try JSONDecoder().decode([String:String].self,from:Data(contentsOf:journal)) : [:]
        func key(_ u:URL)->String {String(u.path.dropFirst(root.path.count+1)).precomposedStringWithCanonicalMapping.lowercased()}
        let from=key(src),to=dest.map(key) ?? ""
        for k in Array(moves.keys) where moves[k]==from {moves[k]=to}
        moves[from]=to
        moves.removeValue(forKey:to)
        try JSONEncoder().encode(moves).write(to:journal,options:.atomic)
        if let dest {try fm.moveItem(at:src,to:dest)}else{try fm.removeItem(at:src)}
    }
    // Only paths enumerated by this process are eligible. Never mirror deletes.
    private func reconcile(_ disk:URL,_ cloud:URL,_ approved:[String]?,automatic:Bool=false,initial:Bool=false,restoreOnly:Bool=false,_ current:()throws->Void)throws->[Obj] {
        let ledger=cloud.appendingPathComponent(".qennel-sync.json")
        try safe(ledger,cloud)
        let old=fm.fileExists(atPath:ledger.path) ? try JSONDecoder().decode([String:String].self,from:Data(contentsOf:ledger)) : [:]
        let journal=cloud.appendingPathComponent(".qennel-moves.json")
        try safe(journal,cloud)
        var moves=fm.fileExists(atPath:journal.path) ? try JSONDecoder().decode([String:String].self,from:Data(contentsOf:journal)) : [:]
        var next=old
        func digest(_ f:URL)throws->String {
            let h=try FileHandle(forReadingFrom:f)
            defer{try? h.close()}
            var sha=SHA256()
            while let chunk=try h.read(upToCount:524288),!chunk.isEmpty{sha.update(data:chunk)}
            return Data(sha.finalize()).base64EncodedString()
        }
        struct Entry {let path:String,hash:String,size:Int}
        func collect(_ root:URL)throws->[String:Entry] {
            var result=[String:Entry]()
            for group in ["synth","drum","seq","fx","lfo","library"] {
                let dir=root.appendingPathComponent(group)
                guard fm.fileExists(atPath:dir.path) else{continue}
                try safe(dir,root)
                let keys:Set<URLResourceKey>=[.isSymbolicLinkKey,.isRegularFileKey,.fileSizeKey]
                var failed=false
                guard let iter=fm.enumerator(at:dir,includingPropertiesForKeys:Array(keys),options:[.skipsHiddenFiles,.skipsPackageDescendants],errorHandler:{_,_ in failed=true;return false}) else{throw Problem("cannot scan "+group)}
                for case let u as URL in iter {
                    let meta=try u.resourceValues(forKeys:keys)
                    if meta.isSymbolicLink != false {iter.skipDescendants();continue}
                    guard meta.isRegularFile==true else{continue}
                    let prefix=root.resolvingSymlinksInPath().path+"/"
                    let absolute=u.resolvingSymlinksInPath().path
                    try ensure(absolute.hasPrefix(prefix),"outside sync folder")
                    let path=String(absolute.dropFirst(prefix.count))
                    let parts=path.lowercased().components(separatedBy:"/")
                    let ext=u.pathExtension.lowercased()
                    switch group {
                    case "drum","synth":
                        guard parts.count==3,["aif","aiff"].contains(ext) else{continue}
                        if group=="synth",try !isSampler(u){continue}
                    case "library":guard parts.count>=3,types.contains(parts[1]),["wav","aif","aiff","loop"].contains(ext) else{continue}
                    case "seq":guard parts.count==4,["drum","synth"].contains(parts[1]),["finger","endless"].contains(parts[2]),ext=="json" else{continue}
                    default:guard parts.count>=3,ext=="json" else{continue}
                    }
                    try safe(u,root)
                    let key=path.precomposedStringWithCanonicalMapping.lowercased()
                    try ensure(result[key]==nil,"ambiguous filename · "+path)
                    result[key]=Entry(path:path,hash:try digest(u),size:meta.fileSize ?? 0)
                }
                try ensure(!failed,"incomplete scan · "+group)
            }
            return result
        }
        let a=try collect(disk),b=try collect(cloud)
        var matched=Set<String>()
        try current()
        var rows=[Obj](),jobs=[String:(String,Entry,Entry?)]()
        for key in Set(a.keys).union(b.keys).sorted() {
            let left=a[key],right=b[key],base=old[key]
            if right != nil {moves.removeValue(forKey:key)}
            if automatic,let left,right==nil,moves[key] != nil {
                if left.hash != base {rows.append(["way":"conflict","path":left.path])}
                continue
            }
            let restorable=["fx/","lfo/","seq/"].contains(where:key.hasPrefix) && key.hasSuffix(".json") && left==nil && right?.hash==base && base != nil
            if restoreOnly && !restorable {continue}
            if automatic,left==nil,right?.hash==base {
                if restorable,let right {rows.append(["way":"missing","path":right.path,"id":key+"|-|"+right.hash+"|device"])}
                continue
            }
            if key.hasPrefix("drum/"),let left,left.hash != right?.hash {
                let diskKit=try Self.kitInfo(disk.appendingPathComponent(left.path))
                if diskKit.marked {
                    if let right,let settings=diskKit.settings {
                        let full=try Self.kitInfo(cloud.appendingPathComponent(right.path))
                        if full.audio,settings==full.settings {
                            matched.insert(key)
                            rows.append(["way":"metadata","path":left.path])
                            continue
                        }
                    }
                    rows.append(["way":"conflict","path":left.path])
                    continue
                }
            }
            if let left,left.hash==right?.hash {next[key]=left.hash;matched.insert(key);continue}
            let way:String
            if left==nil {way="device"}
            else if right==nil {way="cloud"}
            else if left?.hash==base {way="device"}
            else if right?.hash==base {way="cloud"}
            else {way="conflict"}
            let src=(way=="device" ? right:left)!,dst=way=="device" ? left:right
            let id=[key,left?.hash ?? "-",right?.hash ?? "-",way].joined(separator:"|")
            if way != "conflict" {jobs[id]=(way,src,dst)}
            rows.append(["id":id,"path":src.path,"way":way,"size":src.size,"replace":dst != nil,"restore":base != nil && dst==nil])
        }
        if !automatic && approved==nil{return rows}
        // First installation may find a disk already mounted. Import before the next write session.
        let initialized=cloud.appendingPathComponent(".qennel-mirror-v1")
        try safe(initialized,cloud)
        let firstRead=initial && !fm.fileExists(atPath:initialized.path) && moves.isEmpty
        if firstRead {
            for i in rows.indices where rows[i]["way"] as? String=="device" {rows[i]["way"]="pending"}
        }
        let approved=approved ?? jobs.keys.filter{!firstRead || jobs[$0]?.0=="cloud"}.sorted()
        try ensure(Set(approved).count==approved.count && approved.allSatisfy{jobs[$0] != nil},"files changed · scan again")
        let history=cloud.appendingPathComponent(".versions/"+UUID().uuidString)
        for id in approved {
            let (way,src,dst)=jobs[id]!
            let root=way=="device" ? disk:cloud,other=way=="device" ? cloud:disk
            let input=other.appendingPathComponent(src.path),output=root.appendingPathComponent(dst?.path ?? src.path)
            try current();try safe(input,other);try safe(output,root)
            try ensure(src.size>0 && src.size<=128*1024*1024,"unsupported file size · "+src.path)
            let data=try Data(contentsOf:input)
            try ensure(Data(SHA256.hash(data:data)).base64EncodedString()==src.hash,"source changed · "+src.path)
            if way=="device" {
                if input.pathExtension.lowercased()=="json" {
                    try ensure(try data.count<=32768 && (JSONSerialization.jsonObject(with:data)) is Obj,"invalid preset · "+src.path)
                } else if !src.path.lowercased().hasPrefix("library/") {
                    try ensure(data.starts(with:Data("FORM".utf8)) && ["AIFC","AIFF"].contains(String(decoding:data.dropFirst(8).prefix(4),as:UTF8.self)),"invalid aiff · "+src.path)
                }
            }
            if let dst {
                let archive=history.appendingPathComponent(dst.path)
                try safe(archive,cloud)
                try fm.createDirectory(at:archive.deletingLastPathComponent(),withIntermediateDirectories:true)
                try fm.copyItem(at:output,to:archive)
                try ensure(try digest(archive)==dst.hash,"destination changed · "+dst.path)
            }
            try current()
            try fm.createDirectory(at:output.deletingLastPathComponent(),withIntermediateDirectories:true)
            try safe(output,root)
            if let dst {try ensure(try digest(output)==dst.hash,"destination changed · "+dst.path)}
            try data.write(to:output,options:dst==nil ? .withoutOverwriting:.atomic)
            try current()
            try ensure(try digest(output)==src.hash,"verification failed · "+src.path)
            matched.insert(src.path.precomposedStringWithCanonicalMapping.lowercased())
            next[src.path.precomposedStringWithCanonicalMapping.lowercased()]=src.hash
        }
        try current()
        if automatic {
            for (k,to) in moves {
                if b[k] != nil || a[k]==nil {moves.removeValue(forKey:k);continue}
                guard let src=a[k],old[k]==src.hash else{continue}
                if !to.isEmpty {
                    guard let replacement=b[to],replacement.hash==next[to] else{rows.append(["way":"conflict","path":src.path]);continue}
                    let target=disk.appendingPathComponent(a[to]?.path ?? replacement.path)
                    try safe(target,disk)
                    try ensure(try digest(target)==replacement.hash,"check moved copy")
                }
                let original=disk.appendingPathComponent(src.path),archive=history.appendingPathComponent(src.path)
                try current();try safe(original,disk);try safe(archive,cloud)
                try fm.createDirectory(at:archive.deletingLastPathComponent(),withIntermediateDirectories:true)
                try fm.copyItem(at:original,to:archive)
                try ensure(try digest(archive)==src.hash && digest(original)==src.hash,"original changed · kept both")
                try current();try fm.removeItem(at:original)
                next.removeValue(forKey:k);moves.removeValue(forKey:k)
                rows.append(["way":"retired","path":src.path])
            }
            try current()
        }
        if automatic {matchedPresets=Array(matched)}
        if restoreOnly {return rows}
        if next != old || firstRead {try JSONEncoder().encode(next).write(to:ledger,options:.atomic)}
        if automatic && !fm.fileExists(atPath:initialized.path) {try Data("1".utf8).write(to:initialized,options:.withoutOverwriting)}
        if fm.fileExists(atPath:journal.path){try JSONEncoder().encode(moves).write(to:journal,options:.atomic)}
        return rows
    }
}

extension DiskMedia {
    private func testSync(_ root:URL)throws {
        let previousHome=ProcessInfo.processInfo.environment["QENNEL_HOME"]
        setenv("QENNEL_HOME",root.appendingPathComponent("test-backups").path,1)
        defer{if let previousHome{setenv("QENNEL_HOME",previousHome,1)}else{unsetenv("QENNEL_HOME")}}
        let a=root.appendingPathComponent("test-disk"),b=root.appendingPathComponent("test-cloud")
        defer{try? fm.removeItem(at:a);try? fm.removeItem(at:b)}
        for d in [a,b] {try fm.createDirectory(at:d.appendingPathComponent("lfo/spell"),withIntermediateDirectories:true)}
        let path="lfo/spell/example.json",f=a.appendingPathComponent(path),g=b.appendingPathComponent(path)
        func plan()throws->[Obj]{try reconcile(a,b,nil){}}
        func copy(_ row:Obj)throws{_=try reconcile(a,b,[row["id"] as! String]){}}
        let folder=a.appendingPathComponent("synth/check")
        try fm.createDirectory(at:folder,withIntermediateDirectories:true)
        let sidecar=folder.appendingPathComponent("._voice.aif")
        try Data("FORM".utf8).write(to:folder.appendingPathComponent("voice.aif"))
        try (Data([0,5,22,7,0,2,0,0])+Data(count:4088)).write(to:sidecar)
        let extras=try synthMetadata(a)
        try ensure(extras.count==1 && extras["synth/check/._voice.aif"] != nil,"paired metadata")
        try Data(count:4096).write(to:sidecar)
        let other=try synthMetadata(a)
        try ensure(other.isEmpty,"unrelated hidden file")
        try fm.removeItem(at:folder)
        let preset=#"{"kind":"lfo","type":"spell","name":"example","words":[0,0,0,16,0,80,192,-9215],"rec":[5]}"#
        try Data(preset.utf8).write(to:g)
        var parameterEdit:Obj=["path":path,"original":preset,"words":[0,0,0,16,0,0,192,-9215]]
        let saved=try saveParameters(b,parameterEdit)
        try ensure(saved.contains("[0,0,0,16,0,0,192,-9215]") && saved.contains(#""rec":[5]"#),"preserve lfo record")
        try ensure((try? saveParameters(b,parameterEdit))==nil,"stale preset")
        parameterEdit["original"]=saved;parameterEdit["words"]=[0,0,0,16,0,101,192,-9215]
        try ensure((try? saveParameters(b,parameterEdit))==nil,"invalid depth")
        try fm.removeItem(at:g)
        let fx=b.appendingPathComponent("fx/spring/test.json")
        try fm.createDirectory(at:fx.deletingLastPathComponent(),withIntermediateDirectories:true)
        let spring=#"{"kind":"fx","type":"spring","name":"test","words":[5875,11878,6554,11676,0,0,0,0]}"#
        try Data(spring.utf8).write(to:fx)
        let fxSaved=try saveParameters(b,["path":"fx/spring/test.json","original":spring,"words":[6000,11878,6554,11676,0,0,0,0]])
        try ensure(fxSaved.contains("[6000,"),"fx edit")
        try fm.removeItem(at:fx)
        print("FX, SPELL, preserved records, range and stale edits OK")
        try Data("{}".utf8).write(to:f)
        let first=try plan()
        try ensure(first.first?["way"] as? String=="cloud","initial import")
        try copy(first[0])
        try ensure(try plan().isEmpty,"copy check")
        try Data("{ }".utf8).write(to:g)
        let edit=try plan()
        try ensure(edit.first?["way"] as? String=="device","cloud edit")
        try copy(edit[0])
        try Data("{  }".utf8).write(to:g)
        try Data("{   }".utf8).write(to:f)
        try ensure(try plan().first?["way"] as? String=="conflict","block conflict")
        do{try copy(edit[0]);throw CocoaError(.fileWriteUnknown)}catch is Problem{}
        let moved=b.appendingPathComponent("lfo/spell/next.json")
        try Data("{ }".utf8).write(to:f)
        try moveTracked(g,moved,b)
        _=try reconcile(a,b,nil,automatic:true){}
        try ensure(!fm.fileExists(atPath:f.path) && fm.contentsEqual(atPath:a.appendingPathComponent("lfo/spell/next.json").path,andPath:moved.path),"verify moved copy")
        try moveTracked(moved,nil,b)
        _=try reconcile(a,b,nil,automatic:true){}
        try ensure(!fm.fileExists(atPath:a.appendingPathComponent("lfo/spell/next.json").path),"confirmed deletion")
        let conflict=a.appendingPathComponent("lfo/spell/third.json")
        try Data("{}".utf8).write(to:conflict)
        _=try reconcile(a,b,nil,automatic:true){}
        try ensure(fm.contentsEqual(atPath:conflict.path,andPath:b.appendingPathComponent("lfo/spell/third.json").path),"new LFO not imported")
        try fm.removeItem(at:conflict)
        let absent=try reconcile(a,b,nil,automatic:true){}
        let ids=absent.filter{$0["way"] as? String=="missing"}.compactMap{$0["id"] as? String}
        try ensure(ids.count==1 && !fm.fileExists(atPath:conflict.path),"wait for explicit restore")
        _=try reconcile(a,b,ids,restoreOnly:true){}
        try ensure(fm.contentsEqual(atPath:conflict.path,andPath:b.appendingPathComponent("lfo/spell/third.json").path),"verify missing preset restore")
        try ensure((try? reconcile(a,b,ids,restoreOnly:true){})==nil,"never overwrite a reappearing preset")
        let kit="drum/test/kit.aif"
        for root in [a,b]{try fm.createDirectory(at:root.appendingPathComponent("drum/test"),withIntermediateDirectories:true)}
        let header=Data("FORM0000AIFCAPPL".utf8)+Data([0,0,0,6])+Data("op-1{}".utf8)
        let marker=header+Data("APPL".utf8)+Data([0,0,0,10])+Data("kenlkit 1 ".utf8)
        let full=header+Data("SSND".utf8)+Data([0,0,0,10])+Data(count:10)
        try marker.write(to:a.appendingPathComponent(kit));try full.write(to:b.appendingPathComponent(kit))
        _=try reconcile(a,b,nil,automatic:true){}
        try ensure(matchedPresets.contains(kit) && (try? Data(contentsOf:b.appendingPathComponent(kit)))==full,"protect kit audio")
        print("Bidirectional sync, stale plan, moves, deletion, LFO import and conflicts OK")
    }
}
