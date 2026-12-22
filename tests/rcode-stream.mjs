// 回环 HTTP/2 服务，验证上传没结束时就能下发临时结果。
import {createServer} from 'node:http2'
import {spawn} from 'node:child_process'
import assert from 'node:assert/strict'

function reply(text,done){
    const transcript=Buffer.from(text)
    const alt=Buffer.concat([Buffer.from([10,transcript.length]),transcript])
    const result=Buffer.concat([Buffer.from([10,alt.length]),alt,Buffer.from([16,Number(done)])])
    return Buffer.concat([Buffer.from([0,0,0,0,result.length+2,50,result.length]),result])
}
const server=createServer()
let calls=0
server.on("stream",(s,h)=>{
    calls++
    const cancel=calls===2
    assert.equal(h[":path"],"/google.cloud.speech.v2.Speech/StreamingRecognize")
    assert.equal(h[":method"],"POST")
    assert.equal(h["te"],"trailers")
    assert.equal(h["content-type"],"application/grpc")
    assert.equal(cancel?h.authorization:h["x-goog-api-key"],cancel?"Bearer fake":"AIza-test")
    assert(h["x-goog-request-params"].includes("fixture-project"))
    let n=0,data=Buffer.alloc(0)
    s.respond({":status":200,"content-type":"application/grpc"},{waitForTrailers:true})
    s.on("wantTrailers",()=>s.sendTrailers({"grpc-status":"0"}))
    s.on("error",()=>{})
    s.on("data",part=>{
        data=Buffer.concat([data,part])
        while(data.length>=5 && data.length>=5+data.readUInt32BE(1)){
            const frame=data.subarray(5,5+data.readUInt32BE(1))
            data=data.subarray(5+frame.length)
            if(n===0) {
                assert(frame.includes("projects/fixture-project/locations/us/recognizers/_"))
                assert(frame.includes("chirp_3") && frame.includes("cmn-Hans-CN"))
                assert(frame.includes(Buffer.from([8,1,16,128,125,24,1])))
            } else if(n===1) {
                assert.deepEqual([...frame],[42,2,1,2])
                const first=reply("one",false)
                s.write(first.subarray(0,3))
                setTimeout(()=>{ if(!s.destroyed) s.write(first.subarray(3)) },12)
            } else {
                assert.equal(n,2)
                assert(!cancel)
                assert.deepEqual([...frame],[42,2,3,4])
            }
            n++
        }
    })
    s.on("end",()=>{
        if(cancel || s.destroyed) return
        assert.equal(n,3)
        s.end(reply("one two",true))
    })
})
server.listen(0,"127.0.0.1",()=>{
    const child=spawn(process.argv[2],[String(server.address().port)],{stdio:"inherit",env:{...process.env,RCODE_SELFTEST:"stream"}})
    const timer=setTimeout(()=>child.kill(),10000)
    child.on("exit",code=>{
        clearTimeout(timer)
        server.close()
        assert.equal(code,0)
        assert.equal(calls,2)
    })
})
