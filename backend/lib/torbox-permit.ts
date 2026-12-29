import { createHash, createHmac, timingSafeEqual } from "node:crypto";
import type { Database, Profile } from "./types";
import { manifestUrlFor, PUBLIC_BASE_URL, torboxStatus } from "./torbox-fallback";

function enabled(db:Database,p:Profile) {
  return !!(p.is_active && p.torbox_api_key && p.torbox_addon_token && p.torbox_redirect_secret &&
    torboxStatus(db,p).trusted_redirect && db.plugins.some(plugin =>
      plugin.enabled && plugin.user_profile_id === p.user_profile_id &&
      plugin.manifest_url === manifestUrlFor(p.torbox_addon_token!)));
}

function selector(p:Profile) {
  return createHash("sha256").update(p.torbox_redirect_secret!).digest("hex").slice(0,32);
}

function signature(p:Profile, file:string, expires:string, client:string) {
  return createHmac("sha256",p.torbox_redirect_secret!).update(JSON.stringify([
    "discover/v1",p.user_profile_id,p.torbox_addon_token,p.torbox_api_key,file,expires,client
  ])).digest();
}

// Bind to the same connection origin on Vercel. Shared networks are not device identity.
function client(req:Request) {
  return req.headers.get("x-vercel-forwarded-for")?.split(",")[0].trim() ||
    req.headers.get("x-forwarded-for")?.split(",")[0].trim() || "";
}

export function issuePlayback(db:Database,p:Profile,file:string,req:Request,now=Date.now()) {
  if (!enabled(db,p) || !/^(torrent|webdl|usenet):[0-9]+:[0-9]+$/.test(file)) return null;
  const expires=String(Math.floor(now/1000)+120);
  const permit=["d1",selector(p),expires,signature(p,file,expires,client(req)).toString("base64url")].join(".");
  const origin=process.env.VERCEL_ENV==="preview" && process.env.VERCEL_URL
    ? "https://"+process.env.VERCEL_URL : PUBLIC_BASE_URL;
  return origin+"/api/addons/torbox-fallback/"+permit+"/play/"+file.replaceAll(":","/");
}

export function redeemPlayback(db:Database,permit:string,file:string,req:Request,now=Date.now()) {
  const match=/^d1\.([a-f0-9]{32})\.(\d{10})\.([a-zA-Z0-9_-]{43})$/.exec(permit);
  if (!match || Number(match[2])<=Math.floor(now/1000)) return null;
  const p=db.profiles.find(x=>x.torbox_redirect_secret && selector(x)===match[1]);
  if (!p || !enabled(db,p)) return null;
  const expected=signature(p,file,match[2],client(req)).toString("base64url");
  return timingSafeEqual(Buffer.from(match[3]),Buffer.from(expected)) ? p : null;
}

// Only a provider-issued media URL on a published delivery domain may be used.
// The user explicitly trusts this profile's players to receive the CDN Location.
export function allowedDelivery(link:string,key:string) {
  if (!/^https:\/\//i.test(link) || /[\x00-\x20\x7f\\]/.test(link)) return false;
  let u:URL;
  try { u=new URL(link); } catch { return false; }
  if (u.protocol!=="https:" || u.username || u.password || u.port || u.hash || u.pathname==="/" ||
      !/^(?:[a-z0-9-]+\.)+tb-cdn\.(?:cx|io|pw|sh|st|to|earth)$/.test(u.hostname)) return false;
  const tokens=u.searchParams.getAll("token");
  if (tokens.length>1) return false;
  if (tokens[0]===key) u.searchParams.delete("token");
  let other=u.href;
  for(let depth=0;depth<4;depth++){
    if (other.includes(key)) return false;
    const next=other.replace(/%([0-9a-f]{2})/gi,(_,hex)=>String.fromCharCode(parseInt(hex,16)));
    if(next===other) return true;
    other=next;
  }
  return false;
}
