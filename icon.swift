import AppKit
var data=Data()
func word(_ x:Int)->Data{var n=UInt32(x).bigEndian;return Data(bytes:&n,count:4)}
for (key,n) in [("icp4",16),("icp5",32),("icp6",64),("ic07",128),("ic08",256),("ic09",512),("ic10",1024),("ic11",32),("ic12",64),("ic13",256),("ic14",512)]{
let c=CGContext(data:nil,width:n,height:n,bitsPerComponent:8,bytesPerRow:n*4,space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGImageAlphaInfo.premultipliedLast.rawValue)!
c.scaleBy(x:CGFloat(n)/1024,y:CGFloat(n)/1024)
c.setFillColor(red:224/255,green:225/255,blue:226/255,alpha:1)
c.addPath(CGPath(roundedRect:CGRect(x:100,y:100,width:824,height:824),cornerWidth:184,cornerHeight:184,transform:nil));c.fillPath()
c.setStrokeColor(red:37/255,green:38/255,blue:39/255,alpha:1)
c.setLineWidth(n==16 ? 56 : n==32 ? 36 : n==64 ? 25 : 20)
for x in [220,512]{c.strokeEllipse(in:CGRect(x:x,y:366,width:292,height:292))}
c.move(to:CGPoint(x:366,y:366));c.addLine(to:CGPoint(x:658,y:366));c.strokePath()
let png=NSBitmapImageRep(cgImage:c.makeImage()!).representation(using:.png,properties:[:])!
try png.write(to:URL(fileURLWithPath:"build/\(key).png"))
data+=Data(key.utf8)+word(png.count+8)+png
}
try (Data("icns".utf8)+word(data.count+8)+data).write(to:URL(fileURLWithPath:"Qennel.icns"))
