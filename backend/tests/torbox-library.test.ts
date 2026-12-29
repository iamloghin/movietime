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
