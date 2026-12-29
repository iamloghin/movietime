// Design contract only. No deployed handler, storage, provider requests or real credentials.
// The Map models an atomic expiring store. The explicit trust flag is profile-wide,
// never evidence of an individually authenticated device.
import test from "node:test";
import assert from "node:assert/strict";
import {randomBytes} from "node:crypto";
import {publicPlugin} from "../lib/serialize";
import {libraryVideos} from "../lib/torbox-library";
import {findProfileByAddonToken} from "../lib/torbox-fallback";

const origin="https://example.invalid";
const profile={user_profile_id:"FICTION",is_active:true,library:true,allowRedirect:false,
  addonEnabled:true,torbox_addon_token:"a".repeat(48),revision:1};
const token=profile.torbox_addon_token;
const videos=libraryVideos([{kind:"torrent",id:9,name:"synthetic",ready:true,
  files:[{id:0,name:"one.mp4"},{id:7,name:"two.mp4"},{id:8,name:"notes.txt"}]}]);
const permits=new Map<string,{id:string,revision:number,expires:number,owner:string}>();
function enabled() {
  return profile.is_active && profile.library && profile.addonEnabled && profile.allowRedirect;
}
function issue(owner:string,auth:string,id:string,now:number) {
  if (!enabled() || auth!==profile.torbox_addon_token || owner!==profile.user_profile_id ||
      !videos.some(v=>v.id===id)) return null;
  const permit="d1_"+randomBytes(24).toString("base64url");
  permits.set(permit,{id,owner,revision:profile.revision,expires:now+60_000});
  return {url:origin+"/api/addons/torbox-fallback/"+permit+"/play/"+id.split(":").join("/")};
}
function redeem(url:string,now:number,target:string) {
  const u=new URL(url);
  if (u.origin!==origin || u.search || u.hash) return 403;
  const match=/^\/api\/addons\/torbox-fallback\/(d1_[A-Za-z0-9_-]{32})\/play\/(torrent|webdl|usenet)\/(\d+)\/(\d+)$/.exec(u.pathname);
  if (!match) return 403;
  const permit=permits.get(match[1]);
  if (!permit || permit.expires<=now || !enabled() || permit.owner!==profile.user_profile_id ||
      permit.revision!==profile.revision || permit.id!==match.slice(2).join(":") ||
      !videos.some(v=>v.id===permit.id)) return 403;
  const cdn=new URL(target);
  if (cdn.protocol!=="https:" || cdn.username || cdn.password || cdn.port || cdn.hash ||
      cdn.pathname==="/" || !/^(?:[a-z0-9-]+\.)+tb-cdn\.(cx|io|pw|sh|st|to|earth)$/.test(cdn.hostname)) return 502;
  // Return only a simulated status. No network, redirect header or actual key.
  return 302;
}
test("profile plugin serialization is not independent proof of a trusted device",()=>{
  const manifest_url=origin+"/api/addons/torbox-fallback/"+token+"/manifest.json";
  assert.ok(publicPlugin({manifest_url} as Parameters<typeof publicPlugin>[0]).transportUrl===manifest_url);
});
test("default off, exact file, non-interchangeable tickets, revocation and CDN boundary",()=>{
  const selected="torrent:9:0";
  const good="https://fixture.edge.tb-cdn.io/clip?token=fictional-value";
  const create=(id=selected)=>issue("FICTION",token,id,100);
  assert.equal(create(),null);
  profile.allowRedirect=true;
  assert.equal(issue("OTHER",token,selected,100),null);
  assert.equal(issue("FICTION","",selected,100),null);
  for(const id of ["torrent:9:8","torrent:9:99","torrent:10:0","webdl:9:0"]) assert.equal(create(id),null);
  const ticket=create()!;
  assert.ok(!JSON.stringify(ticket).includes(token) && !ticket.url.includes("fictional-value"));
  const permit=new URL(ticket.url).pathname.split("/")[4];
  assert.equal(findProfileByAddonToken({profiles:[profile]} as any,permit),undefined);
  const check=(url=ticket.url)=>redeem(url,200,good);
  assert.equal(check(),302);
  for(const altered of ["torrent/9/7","webdl/9/0","torrent/10/0"])
    assert.equal(check(ticket.url.replace("torrent/9/0",altered)),403);
  for(const bad of ["http://fixture.tb-cdn.io/file","https://fixture.tb-cdn.io.example.invalid/file",
    "https://user@fixture.tb-cdn.io/file","https://fixture.tb-cdn.io:8443/file","https://api.torbox.app/file"])
    assert.equal(redeem(ticket.url,200,bad),502);
  assert.equal(redeem(ticket.url,60100,good),403);
  for(const flag of ["is_active","library","addonEnabled","allowRedirect"] as const) {
    profile[flag]=false; assert.equal(check(),403); assert.equal(create(),null); profile[flag]=true;
  }
  profile.revision++; assert.equal(check(),403);
});
