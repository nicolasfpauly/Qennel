import Cocoa

enum Studio {
    static let prefs=UserDefaults.standard
    static func pick(_ label:String,folder:Bool=false,many:Bool=false)throws->[URL] {
        let p=NSOpenPanel()
        p.message=label;p.canChooseDirectories=folder;p.canChooseFiles = !folder;p.allowsMultipleSelection=many
        guard p.runModal() == .OK else{throw Problem("cancelled")}
        return p.urls
    }
    static func binary(_ url:URL)throws->Obj{
        let b=try Data(contentsOf:url,options:.mappedIfSafe)
        try ensure(url.pathExtension.lowercased()=="knl" && b.count<=4194304,"choose a knl up to 4 mib")
        return ["name":url.lastPathComponent,"data":b.base64EncodedString()]
    }
    static func compile(_ file:URL,_ sdk:URL,_ tc:URL)throws->Obj{
        let temp=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try fm.createDirectory(at:temp,withIntermediateDirectories:false)
        defer{try? fm.removeItem(at:temp)}
        let base=temp.appendingPathComponent("synth_sdk")
        let pack=sdk.appendingPathComponent("tools/kennel/pack.py")
        try ensure(file.lastPathComponent=="plugin.json" && fm.fileExists(atPath:pack.path) && fm.isExecutableFile(atPath:tc.appendingPathComponent("bin/bfin-elf-gcc").path),"check plugin.json, kennel and toolchain folders")
        let src=file.deletingLastPathComponent()
        var root=src
        for _ in 0..<3 {
            if ["synth_sdk","src"].contains(root.lastPathComponent){break}
            root=root.deletingLastPathComponent()
        }
        if !["synth_sdk","src"].contains(root.lastPathComponent){root=src}
        let dir=base.appendingPathComponent(root==src ? "plugins/"+src.lastPathComponent:String(src.path.dropFirst(root.path.count+1)))
        func execute(_ path:String,_ args:[String])throws{
            let p=Process(),log=temp.appendingPathComponent(UUID().uuidString)
            fm.createFile(atPath:log.path,contents:nil)
            let h=try FileHandle(forWritingTo:log)
            defer{try? h.close()}
            p.currentDirectoryURL=temp;p.executableURL=URL(fileURLWithPath:path);p.arguments=args
            p.environment=["PATH":tc.path+"/bin:/opt/homebrew/bin:/usr/bin:/bin","HOME":temp.path,"TMPDIR":temp.path]
            p.standardError=h;p.standardOutput=h
            try p.run();p.waitUntilExit()
            if p.terminationStatus != 0 {throw Problem(String(decoding:try Data(contentsOf:log).suffix(1200),as:UTF8.self))}
        }
        try fm.copyItem(at:sdk.appendingPathComponent("synth_sdk"),to:base)
        func overlay(_ source:URL,_ dst:URL)throws{
            let attr=try source.resourceValues(forKeys:[.isDirectoryKey,.isSymbolicLinkKey])
            try ensure(attr.isSymbolicLink != true && dst.resolvingSymlinksInPath().path.hasPrefix(base.resolvingSymlinksInPath().path),"unsupported source link")
            if attr.isDirectory==true{
                try fm.createDirectory(at:dst,withIntermediateDirectories:true)
                for child in try fm.contentsOfDirectory(at:source,includingPropertiesForKeys:nil,options:.skipsHiddenFiles){
                    try overlay(child,dst.appendingPathComponent(child.lastPathComponent))
                }
            }else{
                if fm.fileExists(atPath:dst.path){try fm.removeItem(at:dst)}
                try fm.copyItem(at:source,to:dst)
            }
        }
        try overlay(root,root==src ? dir:base)
        let out=temp.appendingPathComponent(src.lastPathComponent+".knl")
        let py="/opt/homebrew/bin/python3.14"
        try execute(fm.isExecutableFile(atPath:py) ? py:"/usr/bin/python3",["-B",pack.path,dir.path,"-o",out.path,"--toolchain",tc.path])
        return try binary(out)
    }
    static func handle(_ op:String,_ req:Obj,_ reply:@escaping(Any?,String?)->Void){
        do{
            switch op {
            case "pair":
                let files=try pick("select two .knl builds to compare",many:true)
                try ensure(files.count==2,"choose two .knl builds")
                return reply(try files.sorted{$0.path<$1.path}.map{try binary($0)},nil)
            case "shot":
                guard let b=Data(base64Encoded:req["png"] as? String ?? ""),b.starts(with:[137,80,78,71,13,10,26,10]),b.count<512000 else{throw Problem("invalid screenshot")}
                let name=(req["name"] as? String ?? "").filter{$0.isLetter || $0.isNumber || $0=="-"}
                let dir=fm.homeDirectoryForCurrentUser.appendingPathComponent("Music/Qennel/captures")
                try ensure(!dir.resolvingSymlinksInPath().path.hasPrefix("/Volumes/"),"use local storage")
                try fm.createDirectory(at:dir,withIntermediateDirectories:true)
                try b.write(to:dir.appendingPathComponent(String(name.prefix(32))+"-"+UUID().uuidString+".png"),options:.withoutOverwriting)
                return reply(true,nil)
            case "setup":
                let file=try pick("choose a trusted local plugin.json")[0]
                let sdk=try pick("select the trusted HK ext/kennel folder containing synth_sdk and tools",folder:true)[0]
                let tc=try pick("select the trusted bfin folder containing bin/bfin-elf-gcc",folder:true)[0]
                prefs.removeObject(forKey:"approvedCompiler")
                prefs.set([file.path,sdk.path,tc.path],forKey:"localCompiler")
                return reply(file.deletingLastPathComponent().lastPathComponent,nil)
            case "build","read":
                guard let paths=prefs.stringArray(forKey:"localCompiler"),paths.count==3 else{return reply("",nil)}
                let u=paths.map{URL(fileURLWithPath:$0)}
                if op=="read"{return reply(u[0].deletingLastPathComponent().lastPathComponent,nil)}
                DispatchQueue.global(qos:.userInitiated).async {
                    let result=Result{try compile(u[0],u[1],u[2])}
                    DispatchQueue.main.async{do{reply(try result.get(),nil)}catch{reply(nil,error.localizedDescription)}}
                }
            default:throw Problem("unknown studio action")
            }
        }catch{reply(nil,error.localizedDescription)}
    }
}
