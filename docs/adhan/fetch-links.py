#!/usr/bin/env python3
"""Build links.json from the published adhan-* GitHub releases.

Every region is a release tagged adhan-<region>; every MP3 is an asset of
that release. The GitHub REST API is the source of truth for the download
URL, size and SHA-256 digest; titles come from the release's manifest.json.

Usage: python3 docs/adhan/fetch-links.py   (requires an authenticated `gh`)
"""
import json
import os
import subprocess
import urllib.request

REPO = "devsolux/nuros"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "links.json")


def gh_api(path):
    out = subprocess.check_output(["gh", "api", "--paginate", "--slurp", path])
    pages = json.loads(out)
    return [item for page in pages for item in page] if isinstance(pages[0], list) else pages[0]


def main():
    releases = [r for r in gh_api(f"repos/{REPO}/releases?per_page=100")
                if r["tag_name"].startswith("adhan-") and not r["draft"]
                and any(a["name"].endswith(".mp3") for a in r["assets"])]
    regions = []
    for rel in sorted(releases, key=lambda r: r["tag_name"]):
        assets = {a["name"]: a for a in rel["assets"]}
        titles = {}
        if "manifest.json" in assets:
            with urllib.request.urlopen(assets["manifest.json"]["browser_download_url"], timeout=30) as resp:
                manifest = json.load(resp)
            titles = {f["file"]: f for f in manifest["files"]}
            places = manifest.get("places", "")
        else:
            places = ""
        files = []
        for name in sorted(n for n in assets if n.endswith(".mp3")):
            a = assets[name]
            info = titles.get(name, {})
            files.append({
                "file": name,
                "title": info.get("title", name[:-4]),
                "title_ar": info.get("title_ar", ""),
                "bytes": a["size"],
                "sha256": (a.get("digest") or "").removeprefix("sha256:"),
                "url": a["browser_download_url"],
            })
        regions.append({
            "region": rel["tag_name"].removeprefix("adhan-"),
            "title": rel["name"],
            "places": places,
            "tag": rel["tag_name"],
            "release_url": rel["html_url"],
            "manifest_url": assets["manifest.json"]["browser_download_url"] if "manifest.json" in assets else "",
            "count": len(files),
            "files": files,
        })
    doc = {"repo": REPO, "count": sum(r["count"] for r in regions), "regions": regions}
    with open(OUT, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)
        fh.write("\n")
    print(f"{OUT}: {len(regions)} regions, {doc['count']} files")


if __name__ == "__main__":
    main()
