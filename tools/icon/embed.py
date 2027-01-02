"""embed.py SUNSET CRIMSON OUT NAME ABOUT: writes two pictures as Blood source, as NAME_SUNSET and NAME_CRIMSON."""
import base64, sys

LINE = 160
sunset, crimson, to, what, about = sys.argv[1:]
out = [f"/// {about}, as PNG files in Base64. Made by tools/icon/make.", "namespace app", ""]
for name, path in (("SUNSET", sunset), ("CRIMSON", crimson)):
    text = base64.b64encode(open(path, "rb").read()).decode()
    lines = [text[i:i + LINE] for i in range(0, len(text), LINE)]
    out += [f"const {what}_{name}: [str; {len(lines)}] = [", *(f'    "{x}"' for x in lines), "]", ""]
open(to, "w").write("\n".join(out[:-1]) + "\n")
