# SL replies used by the host tests

Real replies from `https://transport.integration.sl.se/v1/sites/{id}/departures?forecast=500`,
fetched 2026-12-24 (a holiday evening); `odenplan_night` a little later, at 01:35 Swedish time. Each `.gz` is the reply as SL sent it
with `Accept-Encoding: gzip`; the `.json` is the same reply unpacked.

| File | Request | SL's `Date` header |
|---|---|---|
| `slussen` | site 9192 | Thu, 24 Dec 2026 23:09:31 GMT |
| `tcentralen` | site 9001 | Thu, 24 Dec 2026 23:09:46 GMT |
| `tcentralen_metro` | site 9001, `transport=METRO` | Thu, 24 Dec 2026 23:11:00 GMT |
| `odenplan` | site 9117 | Thu, 24 Dec 2026 23:10:16 GMT |
| `odenplan_night` | site 9117; the first metro is cancelled, the next ones are hours away | Fri, 25 Dec 2026 00:35:28 GMT |
| `empty` | site 9192, `transport=SHIP` (no departures) | Thu, 24 Dec 2026 23:10:32 GMT |
| `refused_429.json` | body of an HTTP 429 reply | Thu, 24 Dec 2026 23:10:01 GMT |

`expected` and `scheduled` are Swedish local time (UTC+1 on this date).
