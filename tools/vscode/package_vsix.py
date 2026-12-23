#!/usr/bin/env python3
"""Build the Angels95 VS Code extension (.vsix) without npm or @vscode/vsce.

Cross-platform twin of package-vsix.ps1 (same manifest, same layout), used by CI
to attach the extension to every tagged release:

    python3 tools/vscode/package_vsix.py                      # -> tools/vscode/dist/angels95-<ver>.vsix
    python3 tools/vscode/package_vsix.py --out release --name-suffix=-vscode
                                                              # -> release/angels95-vscode-<ver>.vsix

Install the result with:  code --install-extension angels95-vscode-<ver>.vsix
"""
import argparse
import json
import os
import sys
import zipfile
from xml.sax.saxutils import escape

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(HERE, "angels95")

CONTENT_TYPES = """<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="json" ContentType="application/json" />
  <Default Extension="js" ContentType="application/javascript" />
  <Default Extension="md" ContentType="text/markdown" />
  <Default Extension="txt" ContentType="text/plain" />
  <Default Extension="png" ContentType="image/png" />
  <Default Extension="svg" ContentType="image/svg+xml" />
  <Default Extension="vsixmanifest" ContentType="text/xml" />
</Types>
"""


def manifest(pkg):
    attr = lambda v: escape(str(v), {'"': "&quot;"})
    return f"""<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011">
  <Metadata>
    <Identity Language="en-US" Id="{attr(pkg['name'])}" Version="{attr(pkg['version'])}" Publisher="{attr(pkg['publisher'])}" />
    <DisplayName>{escape(str(pkg.get('displayName', pkg['name'])))}</DisplayName>
    <Description xml:space="preserve">{escape(str(pkg.get('description', '')))}</Description>
    <Tags>angels95,omegatech,ozone,ozls,ozmat,lightningscript,material,syntax,build,run</Tags>
    <Categories>Programming Languages</Categories>
    <GalleryFlags>Public</GalleryFlags>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="{attr(pkg.get('engines', {}).get('vscode', '*'))}" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionDependencies" Value="" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionKind" Value="workspace" />
    </Properties>
  </Metadata>
  <Installation>
    <InstallationTarget Id="Microsoft.VisualStudio.Code" />
  </Installation>
  <Dependencies />
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true" />
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true" />
    <Asset Type="Microsoft.VisualStudio.Services.Icons.Default" Path="extension/media/icon.png" Addressable="true" />
  </Assets>
</PackageManifest>
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default=os.path.join(HERE, "dist"), help="output directory")
    ap.add_argument("--name-suffix", default="", help="inserted after the extension name, e.g. -vscode")
    args = ap.parse_args()

    with open(os.path.join(SOURCE, "package.json"), encoding="utf-8") as f:
        pkg = json.load(f)
    for key in ("name", "version", "publisher"):
        if not pkg.get(key):
            sys.exit(f"package.json: missing '{key}'")
    for rel in (pkg.get("main", "").lstrip("./"), "README.md", "media/icon.png"):
        if rel and not os.path.isfile(os.path.join(SOURCE, rel)):
            sys.exit(f"package.json: referenced file missing: {rel}")

    os.makedirs(args.out, exist_ok=True)
    vsix = os.path.join(args.out, f"{pkg['name']}{args.name_suffix}-{pkg['version']}.vsix")
    files = []
    for root, dirs, names in os.walk(SOURCE):
        dirs[:] = sorted(d for d in dirs if d not in ("node_modules", ".git"))
        for n in sorted(names):
            full = os.path.join(root, n)
            files.append((full, "extension/" + os.path.relpath(full, SOURCE).replace(os.sep, "/")))
    with zipfile.ZipFile(vsix, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("extension.vsixmanifest", manifest(pkg))
        z.writestr("[Content_Types].xml", CONTENT_TYPES)
        for full, arc in files:
            z.write(full, arc)
    print(f"Built {vsix} ({len(files)} files, {os.path.getsize(vsix)} bytes)")


if __name__ == "__main__":
    main()
