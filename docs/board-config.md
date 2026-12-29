# Board configuration

This file has each GitHub identifier that the ticket commands need. If an identifier changes, change it here. The structure follows the board of `JeffreyPeacock/SystemUtils`.

| Item | Value |
|---|---|
| Repository | `JeffreyPeacock/ChickenCam` (public) |
| Owner | `JeffreyPeacock`, a user, not an organization |
| Board | [ChickenCam, number 15](https://github.com/users/JeffreyPeacock/projects/15) (public) |
| Board ID | `PVT_kwHOAdChXs4BxeLZ` |

## Fields

Status: `PVTSSF_lAHOAdChXs4BxeLZzhvWGM8`

| Value | Option ID | Meaning |
|---|---|---|
| Backlog | `adca413b` | filed, not yet triaged |
| Prioritized | `699674a0` | triaged and ranked |
| Ready | `b6fe7c2d` | specified and ready to start |
| In Progress | `0e68311a` | work started |
| Completed | `8da3ebb5` | done and verified |

Priority: `PVTSSF_lAHOAdChXs4BxeLZzhvWGOk`

| Value | Option ID | Meaning |
|---|---|---|
| p1 | `c3ffae57` | highest: the device does not work, or private data is public |
| p2 | `93b0fb03` | high: a main function fails and there is no other method |
| p3 | `05412281` | medium: a function is limited, but there is another method |
| p4 | `c39872e5` | low: a small fault that occurs rarely |
| p5 | `8f810ac6` | lowest: an improvement for later |

Area: `PVTSSF_lAHOAdChXs4BxeLZzhvWGOo`

| Value | Option ID | Covers |
|---|---|---|
| Camera | `c4f71930` | sensor, image sizes, low light, motion detection |
| Firmware | `b28cd37e` | tasks, triggers, roles, WiFi, configuration |
| Web | `c955a7a5` | stream, web page, HTTP servers |
| Hardware | `4fdd2442` | board, power, lamps, PIR sensor, enclosure |
| Tooling | `36585e15` | scripts, CI, build, board check |
| Docs | `ae9db261` | documentation, decisions, datasheets |

## Labels

A user account has no issue types, so a label gives the type: `type:bug`, `type:feature`, `type:task`, `type:security` or `type:docs`. Each ticket has one of them.

Priority is a board field, not a label. There are no component labels, because the project has one application (AD-11 in [Architecture+Design.md](Architecture+Design.md)).

## Views

| Number | Name | Layout | Filter |
|---|---|---|---|
| 1 | ListView | table | none |
| 2 | ChickenCam | board, one column for each status | none |

## Tickets are public

Do not write personal data, secrets or network identification in a ticket, a comment or a board item. `scripts/check-public.sh` does not read them.
