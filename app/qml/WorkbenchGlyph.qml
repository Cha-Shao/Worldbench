import QtQuick
import "Theme.js" as Theme

Canvas {
    id: icon
    property string kind:""
    property color ink:Theme.text
    implicitWidth:18; implicitHeight:18
    onKindChanged:requestPaint()
    onInkChanged:requestPaint()
    onVisibleChanged:if(visible)requestPaint()
    onPaint:{
        const c=getContext("2d")
        c.reset()
        c.scale(width/24,height/24)
        c.lineWidth=1.8;c.lineJoin="round";c.lineCap="round";c.strokeStyle=ink;c.fillStyle=ink
        function line(p) {
            c.moveTo(p[0],p[1])
            for(let i=2;i<p.length;i+=2)c.lineTo(p[i],p[i+1])
        }
        function ring(x,y,r){c.moveTo(x+r,y);c.arc(x,y,r,0,Math.PI*2)}
        c.beginPath()
        switch(kind){
        case "生成":case "地形":case "terrain":
            line([2,19,9,6,13,13,17,8,22,19,2,19]);line([7,10,9,12,11,10]);break
        case "塑形":
            line([3,3,3,21,21,21]);c.moveTo(6,17);c.bezierCurveTo(14,16,9,6,20,5);break
        case "侵蚀":
            line([3,5,11,5,11,11,16,11,16,16,21,16]);line([3,11,7,11,7,17,12,17,12,21]);break
        case "选区":ring(12,12,7);line([12,2,12,7]);line([12,17,12,22]);line([2,12,7,12]);line([17,12,22,12]);break
        case "合成": case "material": case "materialRange":
            line([2,8,12,3,22,8,12,13,2,8]);line([2,12,12,17,22,12]);line([2,16,12,21,22,16]);break
        case "输出":case "输入":
            if(kind==="输入"){c.translate(24,0);c.scale(-1,1)}
            line([12,4,4,4,4,20,12,20]);line([9,12,22,12]);line([17,7,22,12,17,17]);break
        case "空间":case "open":case "closed":
            line([3,7,12,2,21,7,21,17,12,22,3,17,3,7,12,12,21,7]);line([12,12,12,22]);break
        case "噪声":
            c.moveTo(2,12);c.bezierCurveTo(6,-12,16,36,22,12);line([3,19,6,15,9,18]);break
        case "运算":
            line([3,6,10,6]);line([6.5,2.5,6.5,9.5]);line([14,6,21,6]);line([4,14,10,20]);line([10,14,4,20]);line([14,15,21,15]);line([14,19,21,19]);break
        case "filter":line([2,4,22,4,14,13,14,19,10,21,10,13,2,4]);break
        case "search":ring(10,10,6.7);line([15,15,21,21]);break
        case "road":line([3,21,8,3]);line([21,21,16,3]);line([12,4,12,8]);line([12,13,12,19]);break
        case "all":for(let x of [4,14])for(let y of [4,14])c.rect(x,y,6,6);break
        default:ring(5,6,2.5);ring(5,18,2.5);ring(19,12,2.5);line([8,6,12,6,12,18,8,18]);line([12,12,16,12])
        }
        c.stroke()
    }
}
