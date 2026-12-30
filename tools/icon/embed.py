"""embed.py SUNSET CRIMSON OUT: writes the two pictures of the icon as Blood source, for Settings to show."""
import base64, sys

LINE = 160
out = ["/// The app icon in both colors, as PNG files in Base64. Made by tools/icon/make.", "namespace app", ""]
for name, path in zip(("SUNSET", "CRIMSON"), sys.argv[1:3]):
    text = base64.b64encode(open(path, "rb").read()).decode()
    lines = [text[i:i + LINE] for i in range(0, len(text), LINE)]
    out += [f"const ICON_{name}: [str; {len(lines)}] = [", *(f'    "{x}"' for x in lines), "]", ""]
open(sys.argv[3], "w").write("\n".join(out[:-1]) + "\n")
