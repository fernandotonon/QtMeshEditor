// Original low-poly geometry, MIT. Run with Node only to rebuild the sample assets.
import {writeFileSync} from "node:fs"
const write = (file, data) => writeFileSync(new URL(file, import.meta.url), data)
function boxes(parts) {
    const points = [], faces = [], joints = []
    for (const [x,y,z,w,h,d,j=0] of parts) {
        const base = points.length
        for (let i=0; i<8; ++i) {
            points.push([x+(i&1?w:-w)/2,y+(i&2?h:-h)/2,z+(i&4?d:-d)/2])
            joints.push([j,0,0,0])
        }
        for (const [a,b,c,d] of [[0,2,3,1],[4,5,7,6],[0,4,6,2],[1,3,7,5],[0,1,5,4],[2,6,7,3]])
            faces.push([a,b,c].map(i=>base+i),[a,c,d].map(i=>base+i))
    }
    return {points,faces,joints}
}
function obj(name, parts) {
    const {points,faces}=boxes(parts)
    write(name+".obj",points.map(v=>"v "+v.join(" ")).concat(faces.map(t=>"f "+t.map(i=>i+1).join(" "))).join("\n")+"\n")
}
obj("hammer",[[.28,0,0,.8,.07,.07],[.65,0,0,.24,.46,.22]])
obj("anvil",[[0,.4,0,.46,.8,.48],[0,.9,0,1.2,.2,.56],[0,.1,0,.8,.2,.6]])
obj("workshop",[[0,-.1,0,12,.2,9],[0,2,-2,12,4,.2],...[-3,-1.5,0,1.5,3].map(x=>[x,2,-1.8,.16,4,.2])])
const {points,faces,joints}=boxes([
    [-.78,.43,0,.24,.86,.35],[-.42,.43,0,.24,.86,.35],
    [-.6,1.12,0,.66,.75,.44],[-.6,1.73,0,.48,.48,.48],
    [-.6,1.94,0,.57,.18,.55],[-.4,1.74,.25,.13,.08,.08],
    [-.94,1.16,.18,.18,.64,.2],[-.29,1.23,0,.21,.26,.23],[-.14,1.23,0,.34,.2,.23,1],[0,1.23,0,.19,.24,.25,1]
])
const views=[],accessors=[],chunks=[]
let bytes=0
function data(values,type,componentType=5126,extra={}) {
    const array=componentType===5126?new Float32Array(values.flat()):new Uint16Array(values.flat())
    views.push({buffer:0,byteOffset:bytes,byteLength:array.byteLength})
    chunks.push(Buffer.from(array.buffer))
    bytes+=array.byteLength
    accessors.push({bufferView:views.length-1,componentType,count:values.length,type,...extra})
    return accessors.length-1
}
const attributes={
    POSITION:data(points,"VEC3",5126,{min:[-1.03,0,-.275],max:[.095,2.03,.29]}),
    JOINTS_0:data(joints,"VEC4",5123),WEIGHTS_0:data(points.map(()=>[1,0,0,0]),"VEC4")
}
const indices=data(faces.flat(),"SCALAR",5123)
const inverseBindMatrices=data([0,-1.23].map(y=>[1,0,0,0,0,1,0,0,0,0,1,0,0,y,0,1]),"MAT4")
const input=data([0,2.3,2.7,3,3.2,5],"SCALAR",5126,{min:[0],max:[5]})
function motion(name, angles) {
    const translation=data(angles.map(a=>[.29*(Math.cos(a)-1),1.23+.29*Math.sin(a),0]),"VEC3")
    const rotation=data(angles.map(a=>[0,0,Math.sin(a/2),Math.cos(a/2)]),"VEC4")
    return {name, samplers:[rotation,translation].map(output=>({input,output,interpolation:"LINEAR"})),
            channels:["rotation","translation"].map((path,sampler)=>({sampler,target:{node:1,path}}))}
}
const animations=[motion("Strike",[.2,1.19,1.22,0,.18,0]),motion("Recover",[.05,.58,.62,.56,.55,.4])]
write("smith.gltf",JSON.stringify({asset:{version:"2.0"},scene:0,scenes:[{nodes:[0,2]}],
    nodes:[{name:"Root",children:[1]},{name:"Hand",translation:[0,1.23,0]},{name:"Smith",mesh:0,skin:0}],
    meshes:[{primitives:[{attributes,indices}]}],skins:[{joints:[0,1],inverseBindMatrices,skeleton:0}],
    animations,
    buffers:[{byteLength:bytes,uri:"data:application/octet-stream;base64,"+Buffer.concat(chunks).toString("base64")}],
    bufferViews:views,accessors},null,2)+"\n")
obj("leather",[
    [-.6,1.93,0,.59,.22,.57],[-.6,1.53,.20,.5,.15,.18],
    [-.60,1.415,.25,.37,.13,.14],[-.60,1.33,.25,.24,.07,.1],
    ...[-.68,-.43].map(x=>[x,1.74,.25,.055,.075,.04]),
    [-.6,1.01,.23,.6,.55,.08],[-.6,.85,0,.70,.09,.49],
    ...[-.78,-.42].map(x=>[x,.18,0,.28,.36,.43])
])
obj("brass",[
    [-.60,1.86,.01,.60,.05,.58],[-.56,1.89,.303,.09,.1,.04],
    [-.6,.85,.29,.12,.10,.04],...[-.8,-.4].map(x=>[x,1.36,.235,.06,.27,.045]),
    [.65,1.013,.11,.63,.025,.105]
])
obj("hearth",Array.from({length:6},(_,i)=>[1.65,.57+i*.12,-1.65,1.32,.084,.1]))
