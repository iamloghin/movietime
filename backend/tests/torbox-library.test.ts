import test from "node:test";
import assert from "node:assert/strict";
import { libraryVideos } from "../lib/torbox-library";
import type { TorboxItem } from "../lib/torbox-fallback";

const item: TorboxItem = { kind:"webdl", id:4, name:"Trip", ready:true, files:[
  { id:0, name:"Trip/Home.mp4" }, { id:1, name:"sub.srt" },
  { id:2, name:"bad.mkv", infected:true }, { id:3, name:"clip", mimetype:"video/quicktime" }
]};
test("personal videos need no title match and keep provider IDs", () => {
  const files=libraryVideos([item,item,{...item,kind:"usenet"},{...item,kind:"torrent"}]);
  assert.equal(files.length,6);
  assert.equal(files[0].name,"Home.mp4");
  assert.deepEqual(files.map(v=>v.id),["webdl:4:0","webdl:4:3","usenet:4:0","usenet:4:3","torrent:4:0","torrent:4:3"]);
});
test("exclude unavailable and invalid items", () => {
  assert.deepEqual(libraryVideos([{...item,ready:false},{...item,id:-1}]),[]);
});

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
  const media:RequestInit[]=[];
  let redirectMedia=false;
  const requests: Array<[URL,RequestInit]> = [];
  let answer=()=>Response.json({data:"https://test.tb-cdn.io/movie"});
  t.mock.method(globalThis,"fetch",async (url:string,init:RequestInit)=>{
    if (url.startsWith("https://fixture.edge.tb-cdn.io/")) {
      media.push(init);
      if (redirectMedia) return new Response(null,{status:307,headers:{location:"https://example.invalid/"}});
      return new Response(init.method==="HEAD"?null:new Uint8Array([17,18,19]),{
        status:206,headers:{"content-range":"bytes 2-4/9","content-length":"3","set-cookie":"private","location":"https://example.invalid/"}
      });
    }
    if (url.includes("requestdl")) { links++; requests.push([new URL(url),init]); return answer(); }
    return Response.json({data:url.includes("/webdl/")?[{id:9,name:"Home",download_finished:true,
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
  assert.equal((await post({play:"webdl:9:99"})).status,404);
  assert.equal(links,0);
  assert.equal((await (await post({play:"webdl:9:0"})).json()).url,"https://test.tb-cdn.io/movie");
  assert.equal(links,1);
  const [target,init]=requests[0];
  assert.equal(target.pathname,"/v1/api/webdl/requestdl");
  assert.equal(target.searchParams.get("web_id"),"9");
  assert.equal(target.searchParams.get("file_id"),"0");
  assert.equal(target.searchParams.get("redirect"),"false");
  assert.equal(target.searchParams.has("zip_link"),false);
  assert.equal(init.redirect,"manual");
  const cdn="https://test.tb-cdn.io/clip.mp4?signature=mock%2Bvalue";
  answer=()=>new Response(null,{status:307,headers:{Location:cdn}});
  const video=await post({play:"webdl:9:0"});
  assert.equal(video.status,200);
  assert.equal(video.headers.get("cache-control"),"private, no-store");
  assert.deepEqual(await video.json(),{url:cdn});
  const warnings:unknown[]=[];
  t.mock.method(console,"warn",(...args:unknown[])=>warnings.push(args));
  for (const location of ["http://test.tb-cdn.io/file","https://test.tb-cdn.io/test-only",
    "https://test.tb-cdn.sh/test%252Donly","https://test.tb-cdn.to/a?x=test%2Donly",
    "https://test.tb-cdn.io.evil.invalid/video","https://example.invalid/video","/video",
    "https://user@test.tb-cdn.io/file","//test.tb-cdn.io:8443/file","https://127.0.0.1/file",
    "https://example.invalid/test%2Donly","https://api.torbox.app/v1/api/webdl/requestdl","not-a-url"]) {
    answer=()=>new Response(null,{status:307,headers:{Location:location}});
    const bad=await post({play:"webdl:9:0"});
    assert.equal(bad.status,502);
    assert.deepEqual(await bad.json(),{error:"invalid_link"});
  }
  answer=()=>Response.json({detail:"private upstream body"},{status:429});
  assert.equal((await post({play:"webdl:9:0"})).status,429);
  assert.doesNotMatch(JSON.stringify(warnings),/test-only|https:|private upstream body|webdl:9/);
  const {GET,HEAD}=await import("../app/api/v1/torbox/play/route");
  const {playbackTicket}=await import("../lib/torbox-relay");
  const cdnPath="https://fixture.edge.tb-cdn.io/opaque?token=";
  answer=()=>Response.json({success:true,data:cdnPath+"test-only&file=0"});
  const issued=await post({play:"webdl:9:0"});
  assert.equal(issued.status,200);
  const ticket=(await issued.json()).url;
  assert.ok(ticket.includes("/api/v1/torbox/play?t="));
  assert.doesNotMatch(ticket,/test-only|fixture|opaque|tb-cdn/);
  assert.equal(media.length,0);
  const req=(url:string,method="GET")=>new Request(url,{method,headers:{Range:"bytes=2-4",Authorization:"Bearer dummy",Cookie:"dummy"}});
  const part=await GET(req(ticket));
  assert.equal(part.status,206);
  assert.equal(part.headers.get("content-range"),"bytes 2-4/9");
  assert.equal(part.headers.get("set-cookie"),null);
  assert.equal(part.headers.get("location"),null);
  assert.deepEqual([...new Uint8Array(await part.arrayBuffer())],[17,18,19]);
  assert.equal(media[0].redirect,"manual");
  assert.deepEqual(media[0].headers,{"Accept-Encoding":"identity",Range:"bytes=2-4"});
  assert.equal((await HEAD(req(ticket,"HEAD"))).body,null);
  assert.equal((await GET(req(ticket+"a"))).status,403);
  const expired=playbackTicket(profile as unknown as import("../lib/types").Profile,[cdnPath,""],0)!;
  assert.equal((await GET(req(expired))).status,403);
  assert.equal(media.length,2);
  redirectMedia=true;
  assert.equal((await GET(req(ticket))).status,502);
  assert.equal(media.length,3);
  plugin.enabled=false;
  await save();
  assert.equal((await GET(req(ticket))).status,403);
  assert.equal(media.length,3);
  await save();
  assert.equal((await post({play:"webdl:9:0"})).status,403);
});

test("TorBox download contracts use per-kind identifiers without following CDN redirects", async t=>{
  const {resolveTorboxLink}=await import("../lib/torbox-fallback");
  const calls: URL[]=[];
  t.mock.method(globalThis,"fetch",async (url:string)=>{
    calls.push(new URL(url));
    return new Response(null,{status:307,headers:{Location:"https://test.tb-cdn.io/video"}});
  });
  for (const [kind,path,param] of [["torrent","torrents","torrent_id"],["usenet","usenet","usenet_id"],["webdl","webdl","web_id"]] as const) {
    const r=await resolveTorboxLink(kind,"mock-token",15,0);
    assert.equal(r.ok,true);
    const u=calls.pop()!;
    assert.equal(u.origin,"https://api.torbox.app");
    assert.equal(u.pathname,"/v1/api/"+path+"/requestdl");
    assert.equal(u.searchParams.get(param),"15");
    assert.equal(u.searchParams.get("file_id"),"0");
    assert.equal(u.searchParams.get("token"),"mock-token");
    assert.equal(calls.length,0);
  }
});

test("relative API slash is retried only on the original endpoint and CDN locations are never fetched",async t=>{
  const {resolveTorboxLink}=await import("../lib/torbox-fallback");
  const calls:URL[]=[];
  let location="/v1/api/torrents/requestdl/?token=ignored";
  t.mock.method(globalThis,"fetch",async (url:string,init:RequestInit)=>{
    calls.push(new URL(url));
    assert.equal(init.redirect,"manual");
    if (calls.length===2) return Response.json({success:true,data:"https://edge.tb-cdn.earth/a?sig=mock%2Babc"});
    return new Response(null,{status:307,headers:{Location:location}});
  });
  const resolve=()=>resolveTorboxLink("torrent","fixture-key",12,0);
  assert.deepEqual(await resolve(),{ok:true,url:"https://edge.tb-cdn.earth/a?sig=mock%2Babc"});
  assert.equal(calls.length,2);
  assert.equal(calls[1].pathname,"/v1/api/torrents/requestdl/");
  assert.equal(calls[0].search,calls[1].search);
  assert.equal(calls[1].searchParams.get("token"),"fixture-key");
  for (const tld of ["cx","io","pw","sh","st","to","earth"]) {
    location="//edge.tb-cdn."+tld+"/video";
    assert.deepEqual(await resolve(),{ok:true,url:"https:"+location});
  }
  location="/private/link";
  assert.deepEqual(await resolve(),{ok:false,status:307,reason:"invalid_link",shape:"relative",hostClass:"api",scheme:"https",rejection:"host_or_relative"});
  assert.equal(calls.length,10);
  assert.ok(calls.every(u=>u.origin==="https://api.torbox.app"));
});

test("sanitized CDN rejection diagnostics distinguish all remaining HTTPS cases", async t=>{
  const {resolveTorboxLink}=await import("../lib/torbox-fallback");
  let data="";
  t.mock.method(globalThis,"fetch",async()=>Response.json({data}));
  for (const [address,code] of [
    ["https://edge.tb-cdn.to/?x=fixture","root_path"],
    ["https://edge.tb-cdn.io:8443/video","port"],
    ["https://user@edge.tb-cdn.st/video","auth_component"],
    ["https://edge.tb-cdn.pw/video#x","fragment"],
    ["https://edge.tb-cdn.io/video?x=fixture-key","credential_present"],
    ["https://edge.tb-cdn.io/video?x=%25252541","encoding_depth"],
    ["https://edge.tb-cdn.io/video?token=fixture-key&token=second","credential_present"]
  ]) {
    data=address;
    const result=await resolveTorboxLink("torrent","fixture-key",5,0);
    assert.ok(!result.ok);
    assert.equal(result.rejection,code);
    assert.doesNotMatch(JSON.stringify(result),/fixture-key|tb-cdn|https:/);
  }
});
