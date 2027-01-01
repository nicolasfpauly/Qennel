import Cocoa

// Only the sources explicitly registered on this Mac are available to MCP.
enum Companion {
    static let repos=["carlton":"carlton.knl","qatsi":"qatsi.knl","shanti":"tanpura-shanti.knl","transfer":"transfer.knl","jackpot":"jackpot.knl","ploc":"ploc.knl"]
    static func releases(_ names:[String])async -> Obj{
        await withTaskGroup(of:(String,String).self){group in
            for (key,repo) in repos where names.contains(key){
                group.addTask{
                    let url=URL(string:"https://api.github.com/repos/nicolasfpauly/"+repo+"/releases/latest")!
                    var req=URLRequest(url:url,timeoutInterval:10)
                    req.setValue("Qennel-macOS",forHTTPHeaderField:"User-Agent")
                    do{
                        let (data,res)=try await URLSession.shared.data(for:req)
                        guard (res as? HTTPURLResponse)?.statusCode==200,data.count<2_000_000,
                              let obj=try JSONSerialization.jsonObject(with:data) as? Obj,let tag=obj["tag_name"] as? String else{return (key,"")}
                        return (key,String(tag.prefix(60)))
                    }catch{return (key,"")}
                }
            }
            var result=Obj()
            for await (k,v) in group{result[k]=v}
            return result
        }
    }
    static func output(_ name:String,_ data:Data)throws->Obj{
        let root=Library().home.appendingPathComponent("Inbox")
        try ensure(!root.resolvingSymlinksInPath().path.hasPrefix("/Volumes/") && name==URL(fileURLWithPath:name).lastPathComponent && ["knl","aif"].contains((name as NSString).pathExtension),"invalid local output")
        let dir=root.appendingPathComponent(UUID().uuidString)
        try fm.createDirectory(at:dir,withIntermediateDirectories:true)
        let url=dir.appendingPathComponent(name)
        try data.write(to:url,options:.withoutOverwriting)
        let read=try Data(contentsOf:url)
        try ensure(read==data,"inbox verification failed")
        return ["name":name,"bytes":data.count,"sha256":hashData(data),"path":url.path,"status":"local only · review in developer → mcp inbox"]
    }
    static func inbox(_ id:String)throws->Obj{
        let base=Library().home.appendingPathComponent("Inbox")
        var rows=[Obj]()
        for uuid in (try? fm.contentsOfDirectory(atPath:base.path)) ?? [] where UUID(uuidString:uuid) != nil {
            let dir=base.appendingPathComponent(uuid)
            guard dir.standardizedFileURL.path==dir.resolvingSymlinksInPath().path,
                  let list=try? fm.contentsOfDirectory(at:dir,includingPropertiesForKeys:nil),list.count==1,let u=list.first,
                  ["aif","knl"].contains(u.pathExtension),u.standardizedFileURL.path==u.resolvingSymlinksInPath().path,
                  let attrs=try? u.resourceValues(forKeys:[.fileSizeKey,.contentModificationDateKey,.isRegularFileKey]),attrs.isRegularFile==true,(attrs.fileSize ?? Int.max)<=4194304 else{continue}
            if uuid==id{return ["name":u.lastPathComponent,"data":try Data(contentsOf:u).base64EncodedString()]}
            rows.append(["id":uuid,"name":u.lastPathComponent,"date":ISO8601DateFormatter().string(from:attrs.contentModificationDate ?? .distantPast)])
        }
        try ensure(id.isEmpty,"missing inbox file")
        return ["files":rows.sorted{($0["date"] as! String)>($1["date"] as! String)}]
    }
    static func approved(_ p:[String])throws->String{
        try ensure(p.count==3,"choose a source and sdk first")
        let pack=URL(fileURLWithPath:p[1]).appendingPathComponent("tools/kennel/pack.py")
        return hashData(try json(["paths":p,"pack":hashData(try Data(contentsOf:pack))]))
    }
    static func service(_ op:String,_ req:Obj)throws->Obj{
        let prefs=UserDefaults.standard
        switch op{
        case "compile_local_plugin":
            let p=prefs.stringArray(forKey:"localCompiler") ?? []
            let fingerprint=try approved(p)
            try ensure(fingerprint==prefs.string(forKey:"approvedCompiler"),"enable local builds in developer for the selected trusted source")
            let result=try Studio.compile(URL(fileURLWithPath:p[0]),URL(fileURLWithPath:p[1]),URL(fileURLWithPath:p[2]))
            guard let file=result["name"] as? String,let text=result["data"] as? String,let data=Data(base64Encoded:text) else{throw Problem("no build")}
            return try output(file,data)
        case "store_audio_kit":
            guard let file=req["name"] as? String,file.range(of:"^[a-z0-9 _-]{1,24}[.]aif$",options:.regularExpression) != nil,
                  let text=req["bytes"] as? String,text.count<1500000,let data=Data(base64Encoded:text),data.starts(with:"FORM".utf8) else{throw Problem("invalid kit")}
            return try output(file,data)
        default:throw Problem("unsupported command")
        }
    }
}
