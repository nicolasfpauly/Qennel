import Cocoa
import CryptoKit
import DiskArbitration
import IOKit
typealias Obj = [String:Any]
let fm=FileManager.default
func hashData(_ d:Data)->String { SHA256.hash(data:d).map{String(format:"%02x",$0)}.joined() }
struct Problem:LocalizedError {let text:String;init(_ t:String){text=t};var errorDescription:String?{text}}
func ensure(_ b:Bool,_ s:String)throws{if !b{throw Problem(s)}}
func json(_ o:Any)throws->Data{try JSONSerialization.data(withJSONObject:o,options:[.sortedKeys])}
func load(_ url:URL)throws->Obj{
 guard let d=try JSONSerialization.jsonObject(with:Data(contentsOf:url)) as? Obj else{throw Problem("invalid json")}
 return d
}
func regular(_ u:URL,_ limit:Int)throws->Data{
 let v=try u.resourceValues(forKeys:[.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey])
 try ensure(v.isRegularFile==true && v.isSymbolicLink != true && (v.fileSize ?? Int.max)<=limit,"file not allowed")
 return try Data(contentsOf:u)
}
let workshopURL=URL(string:"https://hundekraft.github.io/op1-workshop/beta/")!
func checkBase(_ path:String)throws{
 let bytes=try regular(URL(fileURLWithPath:path),32*1024*1024)
 try ensure(hashData(bytes)=="c5315218f825f143b415ca554516541898abee843d3a236df0b54c04e1fb13a9","expected the official op-1 original os 246 image. checksum mismatch.")
}
struct Build {
 let folder:URL, meta:Obj, id:String
 init(_ url:URL)throws{
  folder=url.deletingLastPathComponent()
  let data=try regular(url,1024*1024)
  guard let m=try JSONSerialization.jsonObject(with:data) as? Obj,
    m["target"] as? String=="OP-1 OG",m["schema"] as? Int==1,
    let name=m["filename"] as? String,name==url.deletingPathExtension().deletingPathExtension().lastPathComponent+".op1",
    name.range(of:"^[a-zA-Z0-9_-]+[.]op1$",options:.regularExpression) != nil,
    let digest=m["sha256"] as? String,digest.count==64,
    m["date"] is String,m["migration"] is Obj,m["workshop"] is Obj,
    m["modules"] is [String],m["hk"] is String,m["nfp"] is String
  else{throw Problem("incomplete build manifest")}
  meta=m;id=hashData(data)
  let side=try regular(folder.appendingPathComponent(name.dropLast(4)+".sha256"),1024)
  try ensure(String(decoding:side,as:UTF8.self).trimmingCharacters(in:.whitespacesAndNewlines)==digest+"  "+name,"invalid sha sidecar")
  _=try image()
  if trusted {_=try plugin(false);_=try plugin(true)}
 }
 var trusted:Bool{
  guard let ref=Bundle.main.url(forResource:"profile",withExtension:"json"),var p=try? load(ref) else{return false}
  var m=meta
  for key in ["date","workshop","notes"]{m.removeValue(forKey:key);p.removeValue(forKey:key)}
  return NSDictionary(dictionary:m).isEqual(to:p)
 }
 func image()throws->Data{
  let bytes=try regular(folder.appendingPathComponent(meta["filename"] as! String),32*1024*1024)
  try ensure(hashData(bytes)==meta["sha256"] as? String,"incorrect firmware hash")
  return bytes
 }
 func plugin(_ rollback:Bool)throws->Data{
  try ensure(trusted,"unapproved profile")
  let rules=meta["migration"] as! Obj
  let p=rollback ? rules["rollback"] as! Obj : (rules["external"] as! [Obj])[0]
  let d=try regular(folder.appendingPathComponent(p["file"] as! String),1048576)
  try ensure(hashData(d)==p["sha256"] as? String,"knl checksum mismatch")
  return d
 }
 var info:Obj{var o=meta;o.removeValue(forKey:"workshop");o["id"]=id;o["trusted"]=trusted;return o}
}
final class Library {
 let home:URL
 var root:URL {get{
   if let p=(try? load(home.appendingPathComponent("settings.json")))?["root"] as? String{return URL(fileURLWithPath:p)}
   return Bundle.main.bundleURL.deletingLastPathComponent().appendingPathComponent("Builds")
 }}
 var history:URL{home.appendingPathComponent("History")}
 var state:URL{home.appendingPathComponent("state.json")}
 var request:URL{home.appendingPathComponent("request.json")}
 var status:Obj{(try? load(state)) ?? ["phase":"idle"]}
 var builds=[Build](),issues=[String]()
 init(){
  home=ProcessInfo.processInfo.environment["QENNEL_HOME"].map{URL(fileURLWithPath:$0)} ?? fm.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support/Qennel")
  try? fm.createDirectory(at:history,withIntermediateDirectories:true)
 }
 func audit(_ event:Obj)throws{
  var o=event;o["time"]=ISO8601DateFormatter().string(from:Date())
  let u=home.appendingPathComponent("journal.jsonl")
  let fd=open(u.path,O_APPEND|O_CREAT|O_WRONLY|O_NOFOLLOW,0o600)
  guard fd>=0 else{throw Problem("log unavailable")}
  let h=FileHandle(fileDescriptor:fd,closeOnDealloc:true)
  try h.write(contentsOf:json(o)+Data([10]));try h.synchronize();try h.close()
 }
 func record(_ phase:String,_ id:String,_ detail:String="")throws{
  let o:Obj=["phase":phase,"id":id,"detail":detail]
  try audit(o);try json(o).write(to:state,options:.atomic)
 }
 func urls(_ base:URL)->[URL]{
  let children=(try? fm.contentsOfDirectory(at:base,includingPropertiesForKeys:nil,options:.skipsHiddenFiles)) ?? []
  return children.flatMap{ u -> [URL] in
   guard let v=try? u.resourceValues(forKeys:[.isDirectoryKey,.isSymbolicLinkKey]),v.isSymbolicLink != true else{return []}
   return v.isDirectory==true ? ((try? fm.contentsOfDirectory(at:u,includingPropertiesForKeys:nil,options:.skipsHiddenFiles)) ?? []):[u]
  }.filter{$0.lastPathComponent.hasSuffix(".build.json")}
 }
 func scan(){
  var found=[String:Build]();issues=[]
  for (u,isArchived) in urls(history).map({($0,true)})+urls(root).map({($0,false)}){
   do{
    let b=try Build(u)
    if found[b.id] != nil {continue}
    if !isArchived && b.trusted {
     let temp=home.appendingPathComponent(UUID().uuidString),dst=history.appendingPathComponent(b.id)
     try fm.createDirectory(at:temp,withIntermediateDirectories:false)
     defer{try? fm.removeItem(at:temp)}
     for name in ["NFP490.op1","NFP490.sha256","NFP490.build.json","Install.knl","Rollback.knl"]{
      try fm.copyItem(at:b.folder.appendingPathComponent(name),to:temp.appendingPathComponent(name))
     }
     let copy=try Build(temp.appendingPathComponent(u.lastPathComponent))
     try ensure(copy.id==b.id,"manifest changed")
     try fm.moveItem(at:temp,to:dst)
     found[b.id]=try Build(dst.appendingPathComponent(u.lastPathComponent))
    } else{found[b.id]=b}
   }catch{issues.append(u.lastPathComponent+" · "+error.localizedDescription)}
  }
  builds=found.values.sorted{($0.meta["date"] as! String)>($1.meta["date"] as! String)}
 }
 func one(_ id:String)throws->Build{
  guard let b=(id.isEmpty ? builds.first:builds.first{$0.id==id}) else{throw Problem("build not found")}
  let current=try Build(b.folder.appendingPathComponent(String((b.meta["filename"] as! String).dropLast(4))+".build.json"))
  try ensure(current.id==b.id,"manifest changed")
  return current
 }
 func summary()->Obj{
  let last=(try? load(home.appendingPathComponent("validated.json"))) ?? [:]
  return ["builds":builds.map{$0.info},"issues":issues,"root":root.path,"state":status,"requested":(try? load(request)) ?? [:],"validated":last]
 }
 func prepare(_ id:String,_ action:String)throws->Obj{
  let b=try one(id);try ensure(b.trusted,"unapproved profile")
  let o:Obj=["id":b.id,"action":action,"armed":false,"message":"confirmation required in qennel"]
  try audit(o);try json(o).write(to:request,options:.atomic);return o
 }
}
struct BootID:Equatable {
 let vid:Int,pid:Int,product:String,label:String,model:String,kind:String,removable:Bool,external:Bool,writable:Bool
 var eligible:Bool{
  let names=(product+" "+model).uppercased()
  return vid==0x2367 && pid==2 && !names.contains("FIELD") &&
   names.range(of:"(^|[^A-Z0-9])OP[- ]?1([^0-9A-Z]|$)",options:.regularExpression) != nil &&
   ["TE-BOOT","TE_BOOT","TEBOOT"].contains(label.uppercased()) &&
   names.contains("BOOT") && kind=="msdos" && removable && external && writable
 }
 var text:String{String(format:"%04x:%04x",vid,pid)+" · "+product+" · "+model+" · "+label+" · "+kind+(eligible ? " · candidat":" · blocked")}
}
struct Volume {
 let id:BootID, url:URL, disk:DADisk, key:UInt64
 static func all()->[Volume]{
  guard let session=DASessionCreate(nil) else{return []}
  return (fm.mountedVolumeURLs(includingResourceValuesForKeys:nil) ?? []).compactMap{u -> Volume? in
   guard u.deletingLastPathComponent().path=="/Volumes",
    let d=DADiskCreateFromVolumePath(nil,session,u as CFURL),
    let props=DADiskCopyDescription(d) as? Obj else{return nil}
   let media=DADiskCopyIOMedia(d)
   guard media != 0 else{return nil}
   defer{IOObjectRelease(media)}
   var key:UInt64=0
   guard IORegistryEntryGetRegistryEntryID(media,&key)==KERN_SUCCESS else{return nil}
   var cur=media
   while IOObjectConformsTo(cur,"IOUSBHostDevice")==0{
    var up:io_registry_entry_t=0
    let ok=IORegistryEntryGetParentEntry(cur,kIOServicePlane,&up)
    if cur != media {IOObjectRelease(cur)}
    guard ok==KERN_SUCCESS else{return nil}
    cur=up
   }
   defer{if cur != media{IOObjectRelease(cur)}}
   func prop(_ name:String)->Any?{IORegistryEntryCreateCFProperty(cur,name as CFString,kCFAllocatorDefault,0)?.takeRetainedValue()}
   guard let vid=prop("idVendor") as? Int,vid==0x2367,let pid=prop("idProduct") as? Int else{return nil}
   let id=BootID(vid:vid,pid:pid,product:prop("USB Product Name") as? String ?? "",label:props[kDADiskDescriptionVolumeNameKey as String] as? String ?? "",model:props[kDADiskDescriptionDeviceModelKey as String] as? String ?? "",kind:props[kDADiskDescriptionVolumeKindKey as String] as? String ?? "",removable:props[kDADiskDescriptionMediaRemovableKey as String] as? Bool==true,external:props[kDADiskDescriptionDeviceInternalKey as String] as? Bool==false,writable:props[kDADiskDescriptionMediaWritableKey as String] as? Bool==true)
   return Volume(id:id,url:u,disk:d,key:key)
  }
 }
 func validate()throws{
  let a=Volume.all()
  try ensure(a.count==1 && a[0].key==key && a[0].url==url && a[0].id==id && id.eligible,"unidentified usb drive")
 }
 func copyVerified(_ b:Build)throws{
  try ensure(b.trusted,"unapproved image")
  let data=try b.image()
  try validate()
  let dir=open(url.path,O_DIRECTORY|O_RDONLY|O_NOFOLLOW)
  guard dir>=0 else{throw Problem("volume unavailable")}
  defer{close(dir)}
  var stat=statfs()
  try ensure(fstatfs(dir,&stat)==0 && UInt64(stat.f_bavail)*UInt64(stat.f_bsize)>=UInt64(data.count),"insufficient space")
  let entries=try fm.contentsOfDirectory(atPath:url.path)
  try ensure(entries.allSatisfy{[".Trashes",".Spotlight-V100",".fseventsd",".metadata_never_index",".DS_Store"].contains($0)},"volume not empty. copy blocked.")
  try validate()
  let name="NFP490.op1"
  let fd=openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0o600)
  guard fd>=0 else{throw Problem("cannot create file")}
  let handle=FileHandle(fileDescriptor:fd,closeOnDealloc:true)
  do {
   try handle.write(contentsOf:data);try handle.synchronize();try handle.close()
   let rd=openat(dir,name,O_RDONLY|O_NOFOLLOW)
   guard rd>=0 else{throw Problem("readback failed")}
   let file=FileHandle(fileDescriptor:rd,closeOnDealloc:true)
   _=fcntl(rd,F_NOCACHE,1)
   let check=try file.readToEnd();try file.close()
   try ensure(check==data,"readback mismatch")
   try validate()
  }catch{
   if (try? validate()) != nil {_=unlinkat(dir,name,0)}
   throw error
  }
 }
}
// Keep the DA session alive through the two asynchronous callbacks.
final class Ejection {
 let session:DASession, whole:DADisk, done:(Bool)->Void
 init?(_ v:Volume,_ done:@escaping(Bool)->Void){
  guard let s=DASessionCreate(nil),let name=DADiskGetBSDName(v.disk),let d=DADiskCreateFromBSDName(nil,s,name),let w=DADiskCopyWholeDisk(d) else{return nil}
  session=s;whole=w;self.done=done
 }
 func start(){
  DASessionSetDispatchQueue(session,.main)
  let ctx=Unmanaged.passRetained(self).toOpaque()
  DADiskUnmount(whole,DADiskUnmountOptions(kDADiskUnmountOptionWhole),{disk,err,ctx in
   guard let ctx=ctx else{return}
   if err != nil {Unmanaged<Ejection>.fromOpaque(ctx).takeRetainedValue().done(false);return}
   DADiskEject(disk,DADiskEjectOptions(kDADiskEjectOptionDefault),{_,err,ctx in
    if let ctx=ctx{Unmanaged<Ejection>.fromOpaque(ctx).takeRetainedValue().done(err==nil)}
   },ctx)
  },ctx)
 }
}
extension App {
 func dev(_ req:Obj)throws->Any {
  let op=req["op"] as? String ?? "",id=req["id"] as? String ?? ""
  switch op {
  case "list","register":
   lib.scan()
   if op=="register" {
    let b=try lib.one(id);try ensure(b.trusted,"unapproved profile")
    try lib.audit(["registered":b.id]);return b.info
   }
   return lib.summary()
  case "verify":lib.scan();let b=try lib.one(id);return ["id":b.id,"sha256":b.meta["sha256"]!,"trusted":b.trusted]
  case "prepare","install":lib.scan();return try lib.prepare(id,op)
  case "status":return lib.summary()
  case "devices":return Volume.all().map{$0.id.text}
  default:break
  }
  try ensure(!server,"available only in the qennel window")
  switch op{
  case "backupFolder","restoreFolder":
   let panel=NSOpenPanel()
   panel.canChooseFiles=false;panel.canChooseDirectories=true
   panel.message=op=="backupFolder" ? "select plugins or content to back up in read-only mode.":"select a knl backup folder to verify and restore."
   if op=="restoreFolder"{panel.directoryURL=lib.home}
   guard panel.runModal() == .OK,let folder=panel.url else{return "cancelled"}
   if op=="backupFolder"{return "backup verified · "+(try lib.backupDirectory(folder))}
   return try lib.restored(folder)
  case "connectMCP":
   let codex=fm.homeDirectoryForCurrentUser.appendingPathComponent(".local/bin/codex")
   let cfg=fm.homeDirectoryForCurrentUser.appendingPathComponent(".codex/config.toml")
   guard let exe=Bundle.main.executableURL else{throw Problem("executable not found")}
   try ensure(!exe.path.contains("/AppTranslocation/"),"move qennel to applications and reopen it.")
   if let current=try? String(contentsOf:cfg,encoding:.utf8),current.contains("[mcp_servers.qennel]"){
    try ensure(current.contains(exe.path),"another qennel path exists. settings unchanged.")
    return "qennel already registered."
   }
   let alert=NSAlert()
   alert.messageText="add qennel to local codex mcp servers?"
   alert.informativeText=exe.path+" --mcp"+String(UnicodeScalar(10))+"grants access to the op-1 inventory, screenshots and logs. device writes require manual confirmation."
   alert.addButton(withTitle:"cancel");alert.addButton(withTitle:"connect")
   guard alert.runModal() == .alertSecondButtonReturn else{return "cancelled"}
   let proc=Process()
   proc.executableURL=codex
   proc.arguments=["mcp","add","qennel","--",exe.path,"--mcp"]
   try proc.run();proc.waitUntilExit()
   try ensure(proc.terminationStatus==0,"codex could not save settings.")
   let saved=try String(contentsOf:cfg,encoding:.utf8)
   try ensure(saved.contains("[mcp_servers.qennel]") && saved.contains(exe.path),"registration not confirmed")
   return "mcp registered. restart chatgpt and open a new codex session."
  case "workshop":
   return NSWorkspace.shared.open(workshopURL)
  case "base","chooseBase":
   let defaults=UserDefaults.standard
   if op=="chooseBase" {
    let panel=NSOpenPanel()
    panel.message="select the official op-1 original os 246 file (.op1). it stays on your mac."
    guard panel.runModal() == .OK,let file=panel.url else{return [:] as Obj}
    try checkBase(file.path)
    defaults.set(file.path,forKey:"teBasePath")
   }
   let sibling=Bundle.main.bundleURL.deletingLastPathComponent().deletingLastPathComponent().appendingPathComponent("Firmwares/op1_246.op1").path
   let path=defaults.string(forKey:"teBasePath") ?? (fm.fileExists(atPath:sibling) ? sibling : "")
   if path.isEmpty{return ["path":"","valid":false] as Obj}
   return ["path":path,"valid":(try? checkBase(path)) != nil] as Obj
  case "folder","compile":
   let panel=NSOpenPanel()
   panel.canChooseFiles=false;panel.canChooseDirectories=true
   panel.message=op=="folder" ? "choose builds folder":"choose a trusted nfp1 source folder. its python scripts will run locally."
   guard panel.runModal() == .OK,let folder=panel.url else{return "cancelled"}
   if op=="folder" {
    try json(["root":folder.path]).write(to:lib.home.appendingPathComponent("settings.json"),options:.atomic)
    return "folder selected."
   }
   try ensure(buildProcess==nil,"building…")
   let p=Process(),log=lib.home.appendingPathComponent("build.log")
   p.executableURL=URL(fileURLWithPath:"/opt/homebrew/bin/python3.14")
   p.arguments=[Bundle.main.path(forResource:"pipeline",ofType:"py")!,folder.path,lib.root.path]
   if let base=UserDefaults.standard.string(forKey:"teBasePath") ?? req["autoBase"] as? String{
    try checkBase(base)
    p.arguments! += ["--base",base]
   }
   try Data().write(to:log)
   let file=try FileHandle(forWritingTo:log)
   p.standardOutput=file;p.standardError=file
   p.terminationHandler={task in DispatchQueue.main.async{
    self.buildProcess=nil
    let msg=task.terminationStatus==0 ? "build verified." : "build failed. see build.log."
    self.view.evaluateJavaScript("compiled('"+msg+"')")
   }}
   try p.run();buildProcess=p;return "building nfp 4.9.0…"
  case "reveal":NSWorkspace.shared.open(lib.home);return true
  case "clearRequest":if fm.fileExists(atPath:lib.request.path){try fm.removeItem(at:lib.request)};return true
  case "cancel":
   try ensure(!copying,"copy in progress")
   armed=nil;try lib.record("cancelled",id);return true
  case "backup":
   let b=try lib.one(id)
   try ensure(b.trusted,"unapproved profile")
   guard let inv=req["inventory"] as? Obj,let rows=inv["rows"] as? [[String]] else{throw Problem("inventory unavailable")}
   let folder=lib.home.appendingPathComponent("Backup-"+UUID().uuidString)
   try fm.createDirectory(at:folder,withIntermediateDirectories:false)
   func save(_ data:Data,_ name:String)throws{
    let url=folder.appendingPathComponent(name)
    try data.write(to:url,options:.atomic)
    let copy=try Data(contentsOf:url)
    try ensure(copy==data,"invalid backup")
   }
   try save(json(inv),"inventory.json")
   for r in rows where r.count>8 && r[3]=="plugins/transfer.knl" {
    let digest=UInt32(r[7],radix:16)
    try ensure(r[1]=="transfer" && (digest==0x9026368d || digest==0xbd2cbd0d),"cannot back up the old copy. replacement blocked.")
    let bytes=try b.plugin(digest==0xbd2cbd0d)
    try ensure(Int(r[6])==bytes.count,"copy size mismatch.")
    try save(bytes,"transfer.knl")
   }
   try lib.audit(["backup":folder.lastPathComponent,"id":id,"type":"inventory + local matching KNL if present"])
   return true
  case "plugin":
   let b=try lib.one(id)
   try ensure(req["core"] as? String==b.meta["core"] as? String && b.trusted,"unrecognised core")
   return [UInt8](try b.plugin(req["rollback"] as? Bool==true))
  case "validated":
   let b=try lib.one(id)
   try ensure(b.trusted && req["core"] as? String==b.meta["core"] as? String,"unrecognised core")
   try json(["id":id,"date":ISO8601DateFormatter().string(from:Date())]).write(to:lib.home.appendingPathComponent("validated.json"),options:.atomic)
   try lib.audit(["validated":id]);return true
  case "checkpoint":
   try ensure(["reconnected","verified","mismatch","plugin-staged","interrupted"].contains(req["phase"] as? String ?? ""),"invalid phase")
   try lib.record(req["phase"] as! String,id);return true
  case "arm":
   let b=try lib.one(id)
   try ensure(armed==nil && !copying && b.trusted && Volume.all().isEmpty,"te drive already mounted, active session or unapproved build.")
   guard let inv=req["inventory"] as? Obj,inv["rows"] is [[String]],let plan=req["plan"] as? [Obj] else{throw Problem("missing inventory")}
   try ensure(!plan.contains{($0["block"] as? Bool)==true},"resolve conflicts before flashing.")
   guard let session=req["session"] as? String,
         let row=try? Sessions().manifest(session),let date=row["date"] as? String,
         let stamp=ISO8601DateFormatter().date(from:date),abs(stamp.timeIntervalSinceNow)<1800
   else{throw Problem("create a fresh disk backup first")}
   let alert=NSAlert()
   alert.messageText="authorise nfp 4.9.0 on your original op-1?"
   alert.informativeText="HK 3.4 beta 25 · "+(b.meta["sha256"] as! String)+"\ncheck backups and power. visible disk files backed up. internal settings may be excluded. single use, valid for 3 minutes."
   alert.addButton(withTitle:"cancel");alert.addButton(withTitle:"authorise flash")
   guard alert.runModal() == .alertSecondButtonReturn else{return false}
   try ensure(Volume.all().isEmpty,"disconnect drive and retry")
   let snapshot=try json(["inventory":inv,"plan":plan,"build":id,"audioSession":session])
   let save=lib.home.appendingPathComponent("before-"+UUID().uuidString+".json")
   try snapshot.write(to:save,options:.atomic)
   let readback=try Data(contentsOf:save);try ensure(snapshot==readback,"unreadable backup")
   try lib.record("waiting",id,save.lastPathComponent)
   armed=(id,ProcessInfo.processInfo.systemUptime+180)
   return true
  default:throw Problem("unknown command")
  }
 }
 func monitor(){
  guard let (id,end)=armed,!copying else{return}
  if ProcessInfo.processInfo.systemUptime>end {armed=nil;try? lib.record("expired",id);return}
  let candidates=Volume.all()
  guard candidates.count==1,let v=candidates.first,v.id.eligible else{return}
  armed=nil;copying=true
  do{
   let b=try lib.one(id)
   try lib.record("copying",id,v.id.text)
   DispatchQueue.global().async{
    do{
     try v.copyVerified(b)
     DispatchQueue.main.async{
      do{
       try v.validate()
       try self.lib.record("ejecting",id)
       guard let job=Ejection(v,{ok in
        self.copying=false
        try? self.lib.record(ok ? "reconnect":"eject-failed",id)
       }) else{throw Problem("eject unavailable")}
       job.start()
      }catch{self.copying=false;try? self.lib.record("eject-failed",id,error.localizedDescription)}
     }
    }catch{DispatchQueue.main.async{self.copying=false;try? self.lib.record("copy-failed",id,error.localizedDescription)}}
   }
  }catch{copying=false;try? lib.record("interrupted",id,error.localizedDescription)}
 }
 func applicationShouldTerminate(_ sender:NSApplication)->NSApplication.TerminateReply{copying ? .terminateCancel:.terminateNow}
}

extension Library {
 // Only read regular plugin files at the selected level, never follow a symlink.
 func backupDirectory(_ folder:URL)throws->String{
  let urls=try fm.contentsOfDirectory(at:folder,includingPropertiesForKeys:nil,options:.skipsHiddenFiles).filter{["knl","op1p"].contains($0.pathExtension.lowercased())}
  try ensure(!urls.isEmpty && urls.count<=256,"choose a folder containing 1 to 256 plugins.")
  let dir=home.appendingPathComponent("KNL-"+UUID().uuidString)
  try fm.createDirectory(at:dir,withIntermediateDirectories:false)
  var hashes=[String:String]()
  for src in urls{
   let data=try regular(src,1048576),dest=dir.appendingPathComponent(src.lastPathComponent)
   try data.write(to:dest,options:.withoutOverwriting)
   let copy=try regular(dest,1048576)
   try ensure(data==copy,"backup failed")
   hashes[src.lastPathComponent]=hashData(copy)
  }
  try json(hashes).write(to:dir.appendingPathComponent("checksums.json"),options:.atomic)
  try audit(["backup":dir.lastPathComponent,"files":hashes])
  return dir.lastPathComponent
 }
 func restored(_ dir:URL)throws->[Obj]{
  try ensure(dir.deletingLastPathComponent().resolvingSymlinksInPath().path==home.resolvingSymlinksInPath().path && dir.lastPathComponent.hasPrefix("KNL-"),"select a qennel knl backup.")
  let hashes=try load(dir.appendingPathComponent("checksums.json"))
  try ensure(hashes.count<=256,"invalid index.")
  return try hashes.keys.sorted().filter{$0.lowercased().hasSuffix(".knl")}.map{name in
   try ensure(!name.contains("/") && !name.contains(":"),"invalid name")
   let data=try regular(dir.appendingPathComponent(name),1048576)
   try ensure(hashData(data)==hashes[name] as? String,"backup checksum mismatch")
   return ["name":name,"data":data.base64EncodedString()]
  }
 }
}
