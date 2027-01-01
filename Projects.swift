import Foundation

extension Sessions {
    func projectDetails(_ id:String)throws->Obj {
        let meta=try manifest(id),base=try folder(id).appendingPathComponent("disk")
        let files=meta["files"] as! [String:String]
        let names=files.keys.sorted()
        let tracks=try projectTracks(base,files)
        let db=try checked(base,"tape.db")
        let tape=files["tape.db"]==nil ? nil:try? TapeIndex(db,tracks.map{$0.frames})
        let last=tape?.clips.map{$0[3]}.max() ?? 0
        let first=tape?.clips.map{$0[2]}.min() ?? 0
        let plugins=names.filter{$0.lowercased().hasSuffix(".knl") || $0.lowercased().hasSuffix(".opmod")}
        return ["clips":tape?.clips ?? [],"indexed":tape != nil,"frames":last,"first":first,
                "rate":tracks[0].rate,"length":tracks.map{$0.frames}.max() ?? 0,
                "plugins":plugins,"presets":names.filter{$0.lowercased().hasPrefix("presets/")}.count,
                "library":names.filter{$0.lowercased().hasPrefix("library/")}.count]
    }
    private func projectTracks(_ base:URL,_ files:[String:String])throws->[DiskAudio]{
        try (1...4).map{i in
            guard let name=files.keys.first(where:{$0.lowercased()=="tape/track_\(i).aif"}) else{throw Problem("missing track")}
            let track=try DiskAudio(checked(base,name),"tape")
            try ensure(track.rate==44100,"unsupported tape sample rate")
            return track
        }
    }
    func preview(_ id:String, separate:Bool=false)throws->Obj {
        let root=try verify(id),files=try manifest(id)["files"] as! [String:String]
        let tracks=try projectTracks(root,files)
        let info=try projectDetails(id)
        let start=info["first"] as? Int ?? 0
        let last=info["frames"] as? Int ?? 0
        let count=min(12*44100,(last>start ? last:tracks.map{$0.frames}.max() ?? 0)-start)
        try ensure(count>0,"no audio")
        if separate {
            let channels=try tracks.map { track -> String in
                if track.frames<=start {return ""}
                return try track.pcm(start,min(count,track.frames-start)).base64EncodedString()
            }
            return ["channels":channels,"count":count,"start":start,"rate":44100]
        }
        var mix=[Int32](repeating:0,count:count)
        for track in tracks where track.frames>start {
            let data=try track.pcm(start,count)
            data.withUnsafeBytes{raw in
                for (j,n) in raw.bindMemory(to:Int16.self).enumerated(){mix[j]+=Int32(n)}
            }
        }
        let peak=max(32768,mix.map{abs($0)}.max() ?? 0)
        let samples=mix.map{Int16(Int64($0)*30000/Int64(peak))}
        return ["pcm":samples.withUnsafeBytes{Data($0).base64EncodedString()},"rate":44100]
    }
}
