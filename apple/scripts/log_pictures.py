"""Prints reduced copies of pictures to the job log as base64 JPEG, one group each.

For looking at a run from places that can read job logs but not download artifacts.
usage: log_pictures.py FILE...      in CI
       log_pictures.py --extract LOG OUT_DIR
"""
import base64
import io
import os
import re
import sys
from PIL import Image


def emit(path):
    img = Image.open(path).convert("RGB")
    img.thumbnail((1100, 1100), Image.LANCZOS)
    buf = io.BytesIO()
    img.save(buf, "JPEG", quality=72, optimize=True)
    text = base64.b64encode(buf.getvalue()).decode()
    print(f"::group::{os.path.basename(path)}")
    for i in range(0, len(text), 4000):
        print("PICTURE", os.path.splitext(os.path.basename(path))[0], text[i : i + 4000])
    print("::endgroup::", flush=True)


def extract(log, out):
    parts = {}
    for name, text in re.findall(r"PICTURE ([\w-]+) ([A-Za-z0-9+/=]+)\s*$", open(log).read(), re.M):
        parts.setdefault(name, []).append(text)
    os.makedirs(out, exist_ok=True)
    for name, chunks in parts.items():
        with open(os.path.join(out, name + ".jpg"), "wb") as f:
            f.write(base64.b64decode("".join(chunks)))
        print(os.path.join(out, name + ".jpg"))


if __name__ == "__main__":
    if sys.argv[1] == "--extract":
        extract(sys.argv[2], sys.argv[3])
    else:
        for p in sys.argv[1:]:
            emit(p)
