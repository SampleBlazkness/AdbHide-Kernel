import base64
import json
import os
import re
import shutil
import stat
import subprocess
import urllib.request
import zipfile

ROOT = r"C:\Users\Sampl\OneDrive\Desktop\AdbHide-Kernel"
REPO = "SampleBlazkness/AdbHide-Kernel"
RUN_ID = "48957491119"

cred = subprocess.run(
    ["git", "credential", "fill"],
    input="protocol=https\nhost=github.com\nusername=SampleBlazkness\n\n",
    capture_output=True, text=True, cwd=ROOT).stdout
token = re.search(r"password=(.+)", cred).group(1).strip()


def api(url, raw=False):
    req = urllib.request.Request(url, headers={
        "Authorization": "Bearer " + token,
        "Accept": "application/vnd.github+json",
        "User-Agent": "adbhide-build",
    })
    with urllib.request.urlopen(req, timeout=120) as r:
        data = r.read()
    return data if raw else json.loads(data)


work = os.path.join(ROOT, ".ci", "work")
shutil.rmtree(work, ignore_errors=True)
os.makedirs(work)

arts = api(f"https://api.github.com/repos/{REPO}/actions/runs/{RUN_ID}/artifacts?per_page=50")
print("artifacts:", len(arts["artifacts"]))
for a in arts["artifacts"]:
    if a.get("expired"):
        continue
    name = a["name"]
    kmi = name.replace("adbhide-kmod-", "")
    blob = api(a["archive_download_url"], raw=True)
    zpath = os.path.join(work, kmi + ".zip")
    with open(zpath, "wb") as f:
        f.write(blob)
    with zipfile.ZipFile(zpath) as z:
        ko = [n for n in z.namelist() if n.endswith("adbhide_kmod.ko")][0]
        data = z.read(ko)
    dst_dir = os.path.join(ROOT, "module", "kmi", kmi)
    os.makedirs(dst_dir, exist_ok=True)
    dst = os.path.join(dst_dir, "adbhide_kmod.ko")
    with open(dst, "wb") as f:
        f.write(data)
    print(f"  {kmi:18s} {len(data):7d} bytes")

prop = os.path.join(ROOT, "module", "module.prop")
s = open(prop, encoding="utf-8").read()
s = s.replace("version=v2.0.1", "version=v2.0.2").replace("versionCode=101", "versionCode=102")
open(prop, "w", encoding="utf-8", newline="\n").write(s)
print("module.prop:", [l for l in s.splitlines() if l.startswith("version")])

out = os.path.join(ROOT, "dist", "AdbHide-v2.0.2-all-kmi.zip")
mod = os.path.join(ROOT, "module")
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for base, _dirs, files in os.walk(mod):
        for f in sorted(files):
            p = os.path.join(base, f)
            arc = os.path.relpath(p, mod).replace(os.sep, "/")
            zi = zipfile.ZipInfo(arc)
            zi.external_attr = (stat.S_IFREG | (0o755 if f.endswith(".sh") else 0o644)) << 16
            zi.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(zi, open(p, "rb").read())
print("built", out, os.path.getsize(out), "bytes")

with zipfile.ZipFile(out) as z:
    print("entries:", len(z.namelist()))
    for n in sorted(z.namelist()):
        print("  ", n, z.getinfo(n).file_size)
