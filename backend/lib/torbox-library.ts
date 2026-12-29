import type { TorboxItem } from "./torbox-fallback";
import { humanSize, isVideoFile } from "./torbox-match";

export function libraryVideos(items: TorboxItem[]) {
  const seen = new Set<string>();
  const videos = [];
  for (const item of items) {
    if (!item.ready || !Number.isSafeInteger(item.id) || item.id < 0) continue;
    for (const file of item.files) {
      if (!file || file.infected || !Number.isSafeInteger(file.id) || file.id < 0) continue;
      const name = String(file.short_name || file.name || file.absolute_path || "").split(/[\\/]/).pop()?.trim();
      if (!name || !(isVideoFile(name) || file.mimetype?.startsWith("video/"))) continue;
      const id = [item.kind, item.id, file.id].join(":");
      if (seen.has(id)) continue;
      seen.add(id);
      const size = file.size ? humanSize(file.size) : "";
      const folder = item.name !== name ? item.name : "";
      videos.push({ id, name, info: [item.kind, size, folder].filter(Boolean).join(" · ") });
    }
  }
  return videos;
}
