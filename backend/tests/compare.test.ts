import test from "node:test";
import assert from "node:assert/strict";
test("Discover checks profile and consent, pages files and resolves only listed videos", async t => {
  const { mkdtemp, writeFile, rm } = await import("node:fs/promises");
  const { tmpdir } = await import("node:os");
  const dir = await mkdtemp(tmpdir()+"/mt-library-");
  t.after(() => rm(dir,{recursive:true,force:true}));
  delete process.env.BLOB_READ_WRITE_TOKEN;
  process.env.MOVIETIME_DB_FILE = dir+"/db.json";
  const { POST } = await import("../app/api/v1/torbox/library/route");
  const token="a".repeat(48);
  const profile={ user_profile_id:"TEST", is_active:true, torbox_api_key:"test-only", torbox_addon_token:token, torbox_library_enabled:false };
  const plugin={ user_profile_id:"TEST", enabled:true, manifest_url:"https://example.invalid/api/addons/torbox-fallback/"+token+"/manifest.json" };
  const save=()=>writeFile(dir+"/db.json",JSON.stringify({profiles:[profile],plugins:[plugin]}));
  const post=(body:object,id="TEST",key=token)=>POST(new Request("https://example.invalid/",{
    method:"POST", headers:{authorization:"Bearer "+key,"x-movietime-profile":id},body:JSON.stringify(body)
  }));
  let links=0;
  const requests: Array<[URL,RequestInit]> = [];
  let answer=()=>Response.json({data:"https://test.tb-cdn.io/movie"});
  t.mock.method(globalThis,"fetch",async (url:string,init:RequestInit)=>{
    if (url.includes("requestdl")) { links++; requests.push([new URL(url),init]); return answer(); }
    return Response.json({data:url.includes("/torrents/")?[{id:9,name:"Home",download_finished:true,
      files:Array.from({length:42},(_,id)=>({id,name:id+".mp4"}))}]:[]});
  });
  await save();
  assert.equal((await post({},"TEST","")).status,401);
  assert.equal((await post({})).status,403);
  profile.torbox_library_enabled=true;
  await save();
  assert.equal((await post({},"OTHER")).status,403);
  const first=await post({});
  assert.equal(first.headers.get("cache-control"),"private, no-store");
  assert.equal((await first.json()).files.length,40);
  assert.equal((await (await post({offset:40})).json()).files.length,2);
  assert.equal((await post({play:"torrent:9:99"})).status,404);
  assert.equal(links,0);

  answer=()=>Response.json({success:true,data:"https://fixture.tb-cdn.io/opaque?token=test-only"});
  const response=await post({play:"torrent:9:0"});
  if (process.env.BASELINE==="yes") {
    assert.equal(response.status,502);
    assert.deepEqual(await response.json(),{error:"invalid_link"});
    console.log("Baseline reproduced: torrent, 200, absolute HTTPS CDN, invalid_link, 502");
  } else {
    assert.equal(response.status,200);
    const {url}=await response.json();
    assert.ok(url.includes("/api/v1/torbox/play?t="));
    assert.doesNotMatch(url,/fixture|test-only|tb-cdn/);
    console.log("Candidate: same synthetic torrent yielded 200 with scoped playback ticket");
  }
});