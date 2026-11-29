# Latch ↔ billing realtime (via gateway)

Latch firmware never contacts billing-service directly — devices stay
offline-first on constrained links. Relay and Trace hold the live billing link
(tier fetch and usage reporting). There is **no gateway-to-device wire format
for the tier yet**: the integrator applies it locally at boot and on
re-provision. Do not describe this as a push until a TLV exists.

```text
billing-service --SSE/webhook--> trace + relay        (tier + usage, today)
billing-service --SSE/webhook--> trace + relay --LEP/LSAK--> latch   (not implemented)
```

## On-device contract (`include/laststate/billing.h`, header-only)

- `ls_billing_apply(&tier, plan)` — called by the integrator at boot and on
  re-provision with `local|pilot|fleet|enterprise`. Nothing in Relay calls the
  device today, so this is an application hook, not a delivered message.
- `ls_billing_admit(&tier, pending)` — gate before buffering: returns 0 when
  the cap is reached so the app can park or drop oldest instead of losing
  newest evidence. The buffer it gates is the integrator's own; Latch's spool
  capacity stays the compile-time `LS_SPOOL_MAX_RECORDS`.
- Caps: local 256, pilot 512, fleet 2048, enterprise 8192 buffered events.
  These are a static on-device policy table keyed by plan name — no
  billing-service entitlement field currently drives them, and changing a plan
  in billing-service changes nothing on the device.
  Metering itself (crash counts → `POST billing-service /v1/usage`) happens in
  relay/trace, never on-device.

## Gateway duties

- Relay caches `GET billing-service /v1/entitlements/{org}` (5 min, fail-open)
  and reports `POST /v1/usage` every 60s.
- Trace applies `POST /v1/admin/organizations/{id}/entitlements` and enforces
  quotas in middleware.
- Power-fail seal, crypto evidence pack and spool durability are unchanged —
  billing only supplies the tier name, it never weakens persistence.
