import test from "node:test";
import assert from "node:assert/strict";
test("Same file through Sources and Discover with synthetic TorBox responses", async t => {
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


  const {GET}=await import("../app/api/addons/torbox-fallback/[token]/play/[kind]/[itemId]/[fileId]/route");
  const legacy=(selected=token)=>GET(new Request("https://example.invalid/"),{params:Promise.resolve({
    token:selected,kind:"torrent",itemId:"9",fileId:"0"
  })});
  assert.equal((await legacy("")).status,404);
  assert.equal(links,0);
  for (const sensitive of [false,true]) {
    const target="https://fixture.tb-cdn.io/opaque?token="+(sensitive?profile.torbox_api_key:"limited-fixture");
    answer=()=>Response.json({success:true,data:target});
    const sources=await legacy();
    const discover=await post({play:"torrent:9:0"});
    const pair=requests.slice(-2);
    for (const [u] of pair) {
      assert.equal(u.pathname,"/v1/api/torrents/requestdl");
      assert.equal(u.searchParams.get("torrent_id"),"9");
      assert.equal(u.searchParams.get("file_id"),"0");
    }
    assert.equal(sources.status,302);
    assert.equal(sources.headers.get("location")===target,true);
    assert.equal(sources.headers.get("location")!.includes(profile.torbox_api_key),sensitive);
    assert.equal(discover.status,sensitive?502:200);
    const body=await discover.json();
    assert.equal(JSON.stringify(body).includes(profile.torbox_api_key),false);
    if (!sensitive) assert.equal(body.url===target,true);
    else assert.equal(body.error,"invalid_link");
    console.log("same selection", {sensitive,sources:sources.status,discover:discover.status});
  }
  assert.equal(links,4);
  profile.is_active=false;
  await save();
  assert.equal((await legacy()).status,404);
  assert.equal((await post({play:"torrent:9:0"})).status,403);
  assert.equal(links,4);
});
