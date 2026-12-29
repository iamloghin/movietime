import test from "node:test";
import assert from "node:assert/strict";

test("Trusted Discover: scoped redirect and unchanged legacy fallback", async t => {
  const { mkdtemp, writeFile, rm } = await import("node:fs/promises");
  const { tmpdir } = await import("node:os");
  const dir = await mkdtemp(tmpdir()+"/mt-library-");
  t.after(() => rm(dir,{recursive:true,force:true}));
  delete process.env.BLOB_READ_WRITE_TOKEN;
  process.env.MOVIETIME_DB_FILE = dir+"/db.json";
  const { POST } = await import("../app/api/v1/torbox/library/route");
  const token="a".repeat(48);
  const profile={ torbox_redirect_secret:null as string|null, user_profile_id:"TEST", is_active:true, torbox_api_key:"test-only", torbox_addon_token:token, torbox_library_enabled:false };
  const plugin={ user_profile_id:"TEST", enabled:true, manifest_url:"https://movietime-sync.vercel.app/api/addons/torbox-fallback/"+token+"/manifest.json" };
  const otherToken="e".repeat(48);
  const other={...profile,user_profile_id:"PARTNER",torbox_api_key:"fiction-partner",torbox_addon_token:otherToken,torbox_library_enabled:true};
  const otherPlugin={...plugin,user_profile_id:"PARTNER",manifest_url:plugin.manifest_url.replace(token,otherToken)};
  const save=()=>writeFile(dir+"/db.json",JSON.stringify({profiles:[profile,other],plugins:[plugin,otherPlugin]}));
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

  answer=()=>Response.json({success:true,data:"https://fixture.tb-cdn.io/clip?token=test-only"});
  t.mock.method(console,"warn",()=>{});
  const select=()=>post({play:"torrent:9:0"});
  assert.equal((await select()).status,502);
  assert.equal((await legacy()).status,302);
  process.env.MOVIETIME_ADMIN_PASSWORD="synthetic-admin-only";
  const {POST:configure}=await import("../app/api/admin/profiles/[userProfileId]/torbox-fallback/route");
  const configureTest=(trust:boolean,auth:string)=>configure(new Request("https://example.invalid/",{
    method:"POST",headers:{"Content-Type":"application/json",authorization:"Bearer "+auth},
    body:JSON.stringify({trusted_redirect:trust})
  }),{params:Promise.resolve({userProfileId:"TEST"})});
  assert.equal((await configureTest(true,"wrong")).status,401);
  const saved=await configureTest(true,"synthetic-admin-only");
  assert.equal(saved.status,200);
  assert.equal((await saved.json()).trusted_redirect,true);
  const adminTicket=(await (await select()).json()).url;
  assert.ok(adminTicket.includes("/play/torrent/9/0"));
  assert.equal((await post({play:"torrent:9:0"},"PARTNER",token)).status,403);
  assert.equal((await post({play:"torrent:9:0"},"TEST",otherToken)).status,403);
  answer=()=>Response.json({success:true,data:"https://fixture.tb-cdn.io/clip?token=fiction-partner"});
  const partner=await post({play:"torrent:9:0"},"PARTNER",otherToken);
  assert.equal(partner.status,502);
  answer=()=>Response.json({success:true,data:"https://fixture.tb-cdn.io/clip?token=test-only"});
  assert.equal((await configureTest(false,"synthetic-admin-only")).status,200);
  assert.equal((await legacy(new URL(adminTicket).pathname.split("/")[4])).status,404);
  assert.equal(links,3);
  profile.torbox_redirect_secret="b".repeat(48);
  await save();
  const issued=await select();
  assert.equal(issued.status,200);
  assert.equal(issued.headers.get("cache-control"),"private, no-store");
  const ticket=(await issued.json()).url;
  assert.ok(!ticket.includes(token) && !ticket.includes(profile.torbox_api_key) && !ticket.includes(profile.torbox_redirect_secret));
  const permit=new URL(ticket).pathname.split("/")[4];
  assert.ok(permit.startsWith("d1."));
  const follow=(fileId="0",kind="torrent",itemId="9",value=permit,ip="")=>GET(new Request(ticket,{headers:{"x-forwarded-for":ip}}),
    {params:Promise.resolve({token:value,kind,itemId,fileId})});
  assert.equal((await follow("7")).status,404);
  assert.equal((await follow("0","webdl")).status,404);
  assert.equal((await follow("0","torrent","10")).status,404);
  assert.equal((await follow("0","torrent","9",permit+"a")).status,404);
  assert.equal((await follow("0","torrent","9",permit,"192.0.2.1")).status,404);
  assert.equal((await post({play:"torrent:9:0"},"OTHER")).status,403);
  assert.equal((await post({play:"torrent:9:0"},"TEST",permit)).status,401);
  assert.equal((await post({play:"torrent:9:99"})).status,404);
  assert.equal(links,3);
  const response=await follow();
  assert.equal(response.status,302);
  assert.ok(response.headers.get("location")?.startsWith("https://fixture.tb-cdn.io/clip?"));
  assert.equal(response.headers.get("referrer-policy"),"no-referrer");
  assert.equal(response.headers.get("cache-control"),"private, no-store");
  assert.equal(response.body,null);
  for(const [u] of requests){
    assert.equal(u.pathname,"/v1/api/torrents/requestdl");
    assert.equal(u.searchParams.get("torrent_id"),"9");
    assert.equal(u.searchParams.get("file_id"),"0");
  }
  assert.equal(requests.at(-1)?.[1].redirect,"manual");
  for(const target of ["http://fixture.tb-cdn.io/file","https://api.torbox.app/file","https://fixture.tb-cdn.io.example.invalid/file",
    "https://fixture.tb-cdn.io:8443/file","https://user@fixture.tb-cdn.io/file","https://fixture.tb-cdn.io/file?x=test-only"]) {
    answer=()=>new Response(null,{status:307,headers:{location:target}});
    assert.equal((await follow()).status,502);
  }
  const {redeemPlayback}=await import("../lib/torbox-permit");
  assert.equal(redeemPlayback({} as any,permit,"torrent:9:0",new Request(ticket),Date.now()+121000),null);
  plugin.enabled=false; await save(); assert.equal((await follow()).status,404);
  plugin.enabled=true; profile.torbox_library_enabled=false; await save(); assert.equal((await follow()).status,404);
  profile.torbox_library_enabled=true; profile.torbox_redirect_secret="c".repeat(48); await save();
  assert.equal((await follow()).status,404);
  profile.torbox_redirect_secret=null; await save(); assert.equal((await follow()).status,404);
});
