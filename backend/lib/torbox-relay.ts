import { createCipheriv, createDecipheriv, createHash, hkdfSync, randomBytes } from "node:crypto";
import type { Database, Profile } from "./types";
import { PUBLIC_BASE_URL, torboxStatus } from "./torbox-fallback";

// Ticket contains only the two encrypted pieces around the removed token.
// Bind it to the profile and both current credentials. No server-side URL cache.
function selector(p: Profile) {
  return createHash("sha256").update(p.torbox_addon_token || "").digest("hex").slice(0,32);
}
function key(p: Profile) {
  return Buffer.from(hkdfSync("sha256", p.torbox_api_key!, p.torbox_addon_token!,
    "MovieTime:playback:v1:" + p.user_profile_id, 32));
}

export function playbackTicket(p: Profile, pieces: [string,string], now = Date.now()) {
  if (!p.torbox_api_key || !p.torbox_addon_token) return null;
  const iv = randomBytes(12);
  const cipher = createCipheriv("aes-256-gcm",key(p),iv);
  const body = JSON.stringify([now+3*60*60*1000,...pieces]);
  const data = Buffer.concat([iv,cipher.update(body),cipher.final(),cipher.getAuthTag()]);
  const ticket = selector(p)+"."+data.toString("base64url");
  const origin = process.env.VERCEL_ENV==="preview" && process.env.VERCEL_URL
    ? "https://"+process.env.VERCEL_URL : PUBLIC_BASE_URL;
  const url = origin+"/api/v1/torbox/play?t="+ticket;
  return url.length < 2000 ? url : null;
}

function destination(db:Database,ticket:string) {
  if (!/^[a-f0-9]{32}\.[A-Za-z0-9_-]{40,2000}$/.test(ticket)) return null;
  const [id,encoded]=ticket.split(".");
  const p=db.profiles.find(x=>x.torbox_addon_token && selector(x)===id);
  if (!p?.is_active || !p.torbox_api_key || !torboxStatus(db,p).torbox_library_enabled) return null;
  try {
    const data=Buffer.from(encoded,"base64url");
    if (data.toString("base64url")!==encoded) return null;
    const cipher=createDecipheriv("aes-256-gcm",key(p),data.subarray(0,12));
    cipher.setAuthTag(data.subarray(-16));
    const [expires,before,after]=JSON.parse(Buffer.concat([
      cipher.update(data.subarray(12,-16)),cipher.final()
    ]).toString());
    if (!Number.isSafeInteger(expires) || expires<=Date.now()) return null;
    const url=new URL(before+encodeURIComponent(p.torbox_api_key)+after);
    if (url.protocol!=="https:" || url.username || url.password || url.port || url.hash ||
        !/^(?:[a-z0-9-]+\.)+tb-cdn\.(?:cx|io|pw|sh|st|to|earth)$/.test(url.hostname) ||
        url.pathname==="/" || url.searchParams.getAll("token").length!==1 ||
        url.searchParams.get("token")!==p.torbox_api_key) return null;
    return url;
  } catch { return null; }
}

export async function relayVideo(req:Request,db:Database) {
  const headers=new Headers({"Cache-Control":"private, no-store","Referrer-Policy":"no-referrer",
    "X-Content-Type-Options":"nosniff","Content-Security-Policy":"default-src 'none'; sandbox"});
  const fail=(status:number)=>new Response(null,{status,headers});
  const url=destination(db,new URL(req.url).searchParams.get("t") || "");
  if (!url) return fail(403);
  const range=req.headers.get("range");
  if (range!==null && !/^bytes=(?:\d{1,18}-\d{0,18}|-\d{1,18})$/.test(range)) return fail(416);
  try {
    const upstream=await fetch(url.href,{method:req.method,redirect:"manual",cache:"no-store",signal:req.signal,
      headers:{"Accept-Encoding":"identity",...(range?{Range:range}:{})}});
    if (![200,206].includes(upstream.status)) {
      await upstream.body?.cancel().catch(()=>{});
      return fail(upstream.status===416?416:502);
    }
    headers.set("Content-Type","application/octet-stream");
    headers.set("Accept-Ranges","bytes");
    const length=upstream.headers.get("content-length");
    const bounds=upstream.headers.get("content-range");
    if (length && /^\d+$/.test(length)) headers.set("Content-Length",length);
    if (bounds && /^bytes \d+-\d+\/(?:\d+|\*)$/.test(bounds)) headers.set("Content-Range",bounds);
    return new Response(req.method==="HEAD"?null:upstream.body,{status:upstream.status,headers});
  } catch { return fail(502); }
}
