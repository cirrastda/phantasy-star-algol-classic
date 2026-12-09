---
name: quality-gate
description: >-
  Use this skill before completing any feature, bugfix, or documentation update
  to run the mandatory automated test suite and verify repository hygiene.
---

# Quality Gate & Verification

## Steps

1. Run the full automated test suite:
   ```powershell
   npm test
   ```
2. Run the end-to-end verification (tests + ROM ingestion):
   ```powershell
   npm run verify:all
   ```
3. Verify repository hygiene:
   - Confirm no `.sms`, `.smd`, `.bin`, `.gsv` files are staged or tracked by Git.
   - Confirm all transition files in `transitions/` pass schema validation.
   - Confirm all locale files (`pt-BR`, `en-US`, `ja-JP`) have matching key sets.
4. Report exact test counts and any skipped/environmental prerequisites clearly.
