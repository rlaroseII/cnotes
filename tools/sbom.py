#!/usr/bin/env python3
"""An SPDX 2.3 SBOM (software bill of materials) for a cnotes release:
the source tarball, and the libraries the binary links against.

    python3 tools/sbom.py VERSION cnotes-VERSION.tar.gz > cnotes-VERSION.spdx.json

It is reproducible: the creation time is the commit's (or
SOURCE_DATE_EPOCH), so the same commit gives the same file."""
import hashlib, json, os, subprocess, sys, time

version, tarball = sys.argv[1], sys.argv[2]
epoch = os.environ.get("SOURCE_DATE_EPOCH") or subprocess.run(
    ["git", "log", "-1", "--format=%ct"], capture_output=True, text=True).stdout.strip()
created = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(int(epoch or 0)))
sha = hashlib.sha256(open(tarball, "rb").read()).hexdigest()
url = "https://github.com/rlaroseII/cnotes"

def pkg(spdxid, name, ver, lic, where, supplier, extra=None):
    p = {"SPDXID": spdxid, "name": name, "versionInfo": ver, "downloadLocation": where,
         "licenseConcluded": lic, "licenseDeclared": lic, "copyrightText": "NOASSERTION",
         "supplier": supplier, "filesAnalyzed": False}
    p.update(extra or {})
    return p

doc = {
    "spdxVersion": "SPDX-2.3",
    "dataLicense": "CC0-1.0",
    "SPDXID": "SPDXRef-DOCUMENT",
    "name": "cnotes-%s" % version,
    "documentNamespace": "%s/releases/v%s/sbom-%s" % (url, version, sha[:16]),
    "creationInfo": {"created": created, "creators": ["Tool: cnotes tools/sbom.py"]},
    "packages": [
        pkg("SPDXRef-cnotes", "cnotes", version, "MIT", "%s/archive/v%s.tar.gz" % (url, version),
            "Person: Richard Joseph Larose Jr.",
            {"checksums": [{"algorithm": "SHA256", "checksumValue": sha}],
             "packageFileName": os.path.basename(tarball),
             "homepage": url,
             "externalRefs": [{"referenceCategory": "PACKAGE-MANAGER", "referenceType": "purl",
                               "referenceLocator": "pkg:github/rlaroseII/cnotes@v%s" % version}]}),
        # Linked at run time, from the system: the version is whatever it has.
        pkg("SPDXRef-ncurses", "ncurses", "NOASSERTION", "X11",
            "https://invisible-island.net/ncurses/", "Person: Thomas E. Dickey"),
        pkg("SPDXRef-libc", "C library (glibc, musl or the system's)", "NOASSERTION",
            "NOASSERTION", "NOASSERTION", "NOASSERTION"),
    ],
    "relationships": [
        {"spdxElementId": "SPDXRef-DOCUMENT", "relationshipType": "DESCRIBES",
         "relatedSpdxElement": "SPDXRef-cnotes"},
        {"spdxElementId": "SPDXRef-cnotes", "relationshipType": "DEPENDS_ON",
         "relatedSpdxElement": "SPDXRef-ncurses"},
        {"spdxElementId": "SPDXRef-cnotes", "relationshipType": "DEPENDS_ON",
         "relatedSpdxElement": "SPDXRef-libc"},
    ],
}
json.dump(doc, sys.stdout, indent=2, sort_keys=True)
sys.stdout.write("\n")
