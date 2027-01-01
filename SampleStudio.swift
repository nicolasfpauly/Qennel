import AVFoundation
import Cocoa

final class SampleStudio {
    static let shared=SampleStudio()
    private var recorder:AVAudioRecorder?
    private var pending=false
    private var request=UUID()

    func handle(_ command:String,_ req:Obj,_ window:NSWindow,_ reply:@escaping (Any?,String?)->Void){
        switch command {
        case "export":
            guard let name=req["name"] as? String,name.range(of:"^[a-z0-9 _-]{1,24}$",options:.regularExpression) != nil,
                  let raw=req["bytes"] as? String,raw.count<2000000,let data=Data(base64Encoded:raw),
                  data.starts(with:Data("FORM".utf8)) else{return reply(nil,"invalid sample")}
            let panel=NSSavePanel()
            panel.nameFieldStringValue=name+".aif"
            panel.allowedContentTypes=[.aiff]
            panel.beginSheetModal(for:window){result in
                guard result == .OK,let url=panel.url else{return reply(false,nil)}
                do{
                    try ensure(!url.resolvingSymlinksInPath().path.hasPrefix("/Volumes/"),"save to your mac and use the preset queue for op-1")
                    try data.write(to:url,options:.atomic)
                    let read=try Data(contentsOf:url)
                    try ensure(read==data,"export verification failed")
                    reply(true,nil)
                }catch{reply(nil,error.localizedDescription)}
            }
        case "record":
            guard !pending,recorder==nil else{return reply(nil,"already recording")}
            pending=true
            let id=UUID();request=id
            AVCaptureDevice.requestAccess(for:.audio){ok in
                DispatchQueue.main.async{
                    guard id==self.request else{return reply(nil,"cancelled")}
                    self.pending=false
                    guard ok else{return reply(nil,"allow microphone access in system settings")}
                    let url=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString+".wav")
                    do{
                        let r=try AVAudioRecorder(url:url,settings:[AVFormatIDKey:kAudioFormatLinearPCM,AVSampleRateKey:44100,AVNumberOfChannelsKey:1,AVLinearPCMBitDepthKey:16,AVLinearPCMIsFloatKey:false,AVLinearPCMIsBigEndianKey:false])
                        try ensure(r.record(forDuration:12),"cannot start microphone")
                        self.recorder=r
                        reply(true,nil)
                    }catch{try? fm.removeItem(at:url);reply(nil,error.localizedDescription)}
                }
            }
        case "cancel","stop":
            request=UUID();pending=false
            guard let r=recorder else{return reply(false,nil)}
            r.stop();recorder=nil
            defer{try? fm.removeItem(at:r.url)}
            if command=="cancel"{return reply(true,nil)}
            do{return reply(try Data(contentsOf:r.url).base64EncodedString(),nil)}
            catch{return reply(nil,error.localizedDescription)}
        default:reply(nil,"unknown sample operation")
        }
    }
}
