import AppKit
var data=Data()
func word(_ x:Int)->Data{var n=UInt32(x).bigEndian;return Data(bytes:&n,count:4)}
for (key,n) in [("icp4",16),("icp5",32),("icp6",64),("ic07",128),("ic08",256),("ic09",512),("ic10",1024),("ic11",32),("ic12",64),("ic13",256),("ic14",512)]{
let c=CGContext(data:nil,width:n,height:n,bitsPerComponent:8,bytesPerRow:n*4,space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGImageAlphaInfo.premultipliedLast.rawValue)!
c.scaleBy(x:CGFloat(n)/1024,y:CGFloat(n)/1024)
// Document silhouette and folded corner. Coordinates in a 1024 pt canvas.
c.translateBy(x:0,y:1024);c.scaleBy(x:1,y:-1)
let paper=CGMutablePath()
paper.move(to:CGPoint(x:244,y:52))
paper.addLine(to:CGPoint(x:620,y:52))
paper.addLine(to:CGPoint(x:866,y:298))
paper.addLine(to:CGPoint(x:866,y:886))
paper.addQuadCurve(to:CGPoint(x:780,y:972),control:CGPoint(x:866,y:972))
paper.addLine(to:CGPoint(x:244,y:972))
paper.addQuadCurve(to:CGPoint(x:158,y:886),control:CGPoint(x:158,y:972))
paper.addLine(to:CGPoint(x:158,y:138))
paper.addQuadCurve(to:CGPoint(x:244,y:52),control:CGPoint(x:158,y:52))
paper.closeSubpath()
c.setFillColor(red:231/255,green:232/255,blue:233/255,alpha:1)
c.setStrokeColor(gray:0.18,alpha:0.35)
c.setLineWidth(max(4,600/CGFloat(n)))
c.addPath(paper);c.drawPath(using:.fillStroke)
c.setFillColor(red:178/255,green:182/255,blue:187/255,alpha:1)
c.move(to:CGPoint(x:620,y:52));c.addLine(to:CGPoint(x:620,y:232))
c.addQuadCurve(to:CGPoint(x:686,y:298),control:CGPoint(x:620,y:298))
c.addLine(to:CGPoint(x:866,y:298));c.fillPath()
let small=n<=16
let y:CGFloat=small ? 538 : 495
let r:CGFloat=small ? 138 : 115
c.setStrokeColor(red:37/255,green:38/255,blue:39/255,alpha:1)
c.setLineWidth(max(18,950/CGFloat(n)))
for x in [512-2*r,512]{c.strokeEllipse(in:CGRect(x:x,y:y-r,width:r*2,height:r*2))}
c.move(to:CGPoint(x:512-r,y:y+r));c.addLine(to:CGPoint(x:512+r,y:y+r));c.strokePath()
if !small {
 // Lowercase knl, optically strengthened at Finder list sizes.
 c.setStrokeColor(red:23/255,green:71/255,blue:172/255,alpha:1)
 c.setLineWidth(max(21,1024/CGFloat(n)))
 c.setLineCap(.square)
 c.move(to:CGPoint(x:374,y:717));c.addLine(to:CGPoint(x:374,y:867))
 c.move(to:CGPoint(x:378,y:823));c.addLine(to:CGPoint(x:460,y:765))
 c.move(to:CGPoint(x:412,y:800));c.addLine(to:CGPoint(x:463,y:867))
 c.move(to:CGPoint(x:506,y:867));c.addLine(to:CGPoint(x:506,y:766))
 c.move(to:CGPoint(x:506,y:811));c.addCurve(to:CGPoint(x:596,y:806),control1:CGPoint(x:506,y:749),control2:CGPoint(x:596,y:745))
 c.addLine(to:CGPoint(x:596,y:867))
 c.move(to:CGPoint(x:650,y:717));c.addLine(to:CGPoint(x:650,y:867));c.strokePath()
}
let png=NSBitmapImageRep(cgImage:c.makeImage()!).representation(using:.png,properties:[:])!
try png.write(to:URL(fileURLWithPath:"build/doc-\(key).png"))
data+=Data(key.utf8)+word(png.count+8)+png
}
try (Data("icns".utf8)+word(data.count+8)+data).write(to:URL(fileURLWithPath:"KNL.icns"))

// Badge for Finder's system-generated document template.
do {
 let c=CGContext(data:nil,width:512,height:512,bitsPerComponent:8,bytesPerRow:2048,space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGImageAlphaInfo.premultipliedLast.rawValue)!
 c.setStrokeColor(red:0.145,green:0.149,blue:0.153,alpha:1)
 c.setLineWidth(19)
 for x in [24,256] { c.strokeEllipse(in:CGRect(x:x,y:140,width:232,height:232)) }
 c.move(to:CGPoint(x:140,y:140)); c.addLine(to:CGPoint(x:372,y:140)); c.strokePath()
 try NSBitmapImageRep(cgImage:c.makeImage()!).representation(using:.png,properties:[:])!.write(to:URL(fileURLWithPath:"KNLBadge.png"))
}
