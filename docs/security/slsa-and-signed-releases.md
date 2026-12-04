# SLSA provenance and signed releases

This document describes what Latch already does and what is **prepared but not
yet active** for SLSA build provenance and signed releases. It does **not**
claim any release is currently signed, that SLSA Signed-Releases is satisfied,
or that any audit has occurred. OpenSSF Scorecard `Signed-Releases` remains
**0** until a maintainer publishes a signed release with verifiable artifacts.

## What already exists (verified in this repository)

- **`actions/attest`** (SHA-pinned `1e69f48acb82d1966a394da916b4c1698aa569d6`,
  `# v4`) in `.github/workflows/release.yml` generates in-toto/SLSA provenance
  attestations for release artifacts (`dist/*.zip`, `dist/*.tar.gz`,
  `dist/latch.spdx.json`, `dist/SHA256SUMS`) with `id-token: write` +
  `attestations: write`. This requires an actual tag-triggered release run; no
  release has been published from this change set.
- **Signed annotated tag requirement** in `.github/workflows/release.yml`
  (`git verify-tag`) for stable (`vX.Y.Z`, `X >= 1`, non-prerelease) releases.
  A human must create a GPG/SSH-signed annotated tag; nothing is signed here.
- **Reproducible build check** in `.github/workflows/reproducible.yml`
  (`SOURCE_DATE_EPOCH`, `cmp` of two `liblatch.a` builds). Reproducibility
  supports, but does not by itself prove, provenance.
- **SBOM** produced for releases. `tools/generate_sbom.py` emits SPDX-2.3 JSON
  (already used by `release.yml`). This change adds **syft** scaffolding.
- **SHA-pinned actions** everywhere; least-privilege `permissions`. See
  `.github/workflows/scorecard.yml`.

## SBOM with syft

- **Scaffolding:** `.github/workflows/sbom.yml` uses
  `anchore/sbom-action` (syft), pinned to
  `cbc38865ddc58538a945a03d89c790e960422bf2` (`# v0.24.4`), `format:
  spdx-json`, plus the repository-owned `tools/generate_sbom.py`, uploading
  artifacts only (no publishing).
- **Local generation:** `syft` can generate an SPDX SBOM, e.g.
  `syft . -o spdx-json=sbom.spdx.json`. The generated file is **not** committed
  and is not a build output stored in git; it is produced on demand. Verify
  locally; nothing is pushed.
- **Release path:** `release.yml` already attaches `dist/latch.spdx.json` and
  attests it. The repository also emits `syft`-format scaffolding; both are
  additive and do not weaken `tools/generate_sbom.py`.

## SLSA scaffolding

`.github/workflows/slsa.yml` is repo-side scaffolding for
`slsa-framework/slsa-github-generator` `generator_generic_slsa3.yml`, pinned to
`f7dd8c54c2067bafc12ca7a55595d5ee9b75204a` (`# v2.1.0`), `id-token: write`.
**Not run and nothing published.** Wiring it into `release.yml`, or calling it
with `base64-subjects`, requires a maintainer to authorize a release.

Notes / honest limitations:

- slsa-github-generator documents pinning to its published `vX.Y.Z` tag; we pin
  to the resolved commit SHA. Re-verify tag-to-SHA mapping on upgrade. No gate
  is relaxed.
- **SLSA provenance is not a security audit.** `docs/security/audit-evidence.md`
  and `docs/SECURITY_AUDIT_REPORT.md` state independent audit has **not** been
  performed. Provenance attests *how* an artifact was built, not that the
  source is correct or that any audit happened.

## Signed-release scaffolding

`.github/workflows/sign-release.yml` is repo-side scaffolding for keyless
Sigstore/cosign signing (`sigstore/cosign-installer`, pinned
`881c63bd87e38389154debd8331404ce7ca8a3ab`, `# v4.1.4`; `id-token: write`;
`cosign sign-blob --bundle`). **Nothing is published; no key is stored.**
Combined with the existing `actions/attest` provenance and signed-tag
verification in `release.yml`, a maintainer can enable signed releases. **No
signed release exists yet; Signed-Releases remains 0; no audit is claimed.**

## Human / maintainer steps to reach Signed-Releases (not done here)

1. Create a GPG or SSH key; configure git signing; create a signed annotated
   tag `git tag -s vX.Y.Z`.
2. Publish a release from `prod` (tag pushed by a human) letting `release.yml`
   run; verify `actions/attest` provenance and `SHA256SUMS`.
3. Optionally enable `slsa.yml` / `sign-release.yml`; upload `.sigstore.json`
   / `.sig` artifacts. Verify with `gh attestation verify` or `cosign verify-blob`.
4. Only then can OpenSSF Scorecard `Signed-Releases` be re-evaluated. **Do not
   claim 10 locally.**
