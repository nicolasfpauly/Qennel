import AVFoundation
import Foundation

final class PresetPlayer {
    private var player: AVAudioPlayer?
    private let names = ["wavetable","taffy","pew","elg","reactor"]

    func stop() {
        generation += 1
        if let old = player {
            old.setVolume(0, fadeDuration: 0.012)
            DispatchQueue.main.asyncAfter(deadline:.now()+0.016) {old.stop()}
            player = nil
        }
    }

    private var generation = 0
    private let renderer = DispatchQueue(label:"design.nfp.Qennel.preview",qos:.userInitiated)
    private let helpers:Set<String> = {
        guard let url=Bundle.main.url(forResource:"engines",withExtension:"txt"),
              let list=try? String(contentsOf:url,encoding:.utf8) else{return []}
        return Set(list.split(separator:"\n").map(String.init))
    }()

    func play(_ request:[String:Any], reply:@escaping (Any?,String?)->Void) {
        guard let engine = request["audition"] as? String,
              let knobs = request["knobs"] as? [Int], knobs.count == 8,
              let adsr = request["adsr"] as? [Int], adsr.count == 4,
              (knobs + adsr).allSatisfy({(0...32767).contains($0)}),
              let octave = request["octave"] as? Int, (-4...4).contains(octave)
        else {return reply(false,nil)}
        let extra = request["extra"] as? [Int] ?? []
        guard extra.isEmpty || (engine=="infekt" && extra.count==138 && extra.allSatisfy({(0...32767).contains($0)}))
        else{return reply(false,nil)}
        stop()
        let ticket=generation
        if let index=names.firstIndex(of:engine) {
            var pcm=[Int16](repeating:0,count:88200)
            q_render(Int32(index),knobs.map{Int16($0)},adsr.map{Int16($0)},Int32(octave),&pcm)
            return output(pcm.withUnsafeBytes{Data($0)},reply)
        }
        guard helpers.contains(engine),!engine.contains("/") else{return reply(false,nil)}
        let args=(knobs+adsr+[octave]+extra).map{String($0)}
        let executable=Bundle.main.bundleURL.appendingPathComponent("Contents/Helpers/"+engine)
        renderer.async {
            let audio=Self.render(executable,args)
            DispatchQueue.main.async {
                guard self.generation==ticket else{return reply(false,nil)}
                guard let audio=audio else{return reply(nil,"could not render "+engine)}
                self.output(audio,reply)
            }
        }
    }

    // Each host starts with clean engine state. Only bundled, signed renderers are used.
    private static func render(_ executable:URL,_ args:[String])->Data? {
        let task=Process(), pipe=Pipe()
        task.executableURL=executable
        task.arguments=args
        task.standardOutput=pipe
        task.standardInput=FileHandle.nullDevice
        do {
            try task.run()
            DispatchQueue.global().asyncAfter(deadline:.now()+2) {
                if task.isRunning {task.terminate()}
            }
            let pcm=pipe.fileHandleForReading.readDataToEndOfFile()
            task.waitUntilExit()
            guard task.terminationStatus==0,pcm.count==176400 else{return nil}
            return pcm
        } catch {return nil}
    }

    private func output(_ pcm:Data,_ reply:(Any?,String?)->Void) {
        guard pcm.contains(where:{$0 != 0}) else{return reply(nil,"this preset is silent")}
        var wave = Data()
        func write(_ n: UInt32) {
            var value = n.littleEndian
            withUnsafeBytes(of:&value) {wave.append(contentsOf:$0)}
        }
        let size = UInt32(pcm.count)
        wave.append(contentsOf:"RIFF".utf8)
        write(size+36)
        wave.append(contentsOf:"WAVEfmt ".utf8)
        write(16); write(0x00010001); write(44100); write(88200); write(0x00100002)
        wave.append(contentsOf:"data".utf8)
        write(size)
        wave.append(pcm)
        do {
            let next=try AVAudioPlayer(data:wave)
            guard next.prepareToPlay() else{return reply(false,nil)}
            player=next
            reply(next.play(),nil)
        } catch {reply(nil,error.localizedDescription)}
    }
}
