# TOCHE assistant: message → actions

The model reads one chat message and returns JSON only:

```json
{"actions": [ { "type": "...", ...fields } ]}
```

Fields that the message does not mention are left out. Names are copied from the
message with tidy capitalisation ("bELINDA'S GATE" → "Belinda's gate"); the web app
matches them to real records. Dates are words the app resolves:
`today`, `yesterday`, `tomorrow`, `last_mon`…`last_sun` (most recent past day),
`next_mon`…`next_sun` (coming day), or `MM-DD`.

| type | fields |
|---|---|
| `add_expense` | `project`, `amount`, `category` (Materials, Subcontractor, Equipment, Permits, Fuel, Other), `vendor`, `date`, `note` |
| `log_time` | `worker`, `project`, `date`, `hours`, `start`, `end` (HH:MM). "full day" = 8 h, "half day" = 4 h |
| `add_booking` | `worker`, `project`, `date`, `start`, `end`, `title` (future crew scheduling) |
| `create_project` | `name`, `client`, `value`, `type` (Renovation, New build, Addition, Deck & outdoor, Kitchen & bath, Commercial, Repair) |
| `create_client` | `name`, `phone`, `email`, `address` |
| `create_task` | `title`, `project`, `assignee`, `due` |
| `create_estimate` | `client`, `project`, `title`, `amount` |
| `create_invoice` | `project`, `client`, `amount`, `note` |
| `payment_received` | `project`, `client`, `amount`, `date` |
| `set_stage` | `project`, `stage` (Lead, Estimating, Scheduled, In progress, Punch list, Complete) |
| `set_progress` | `project`, `percent` |
| `query` | `topic` (spent, hours, unpaid, schedule, summary), `project`, `worker`, `period` (today, this_week, last_week, this_month) |
| `unknown` | — (message is not something the app can do) |

A message can produce several actions ("Minh and Ravi worked full day on the gate"
→ two `log_time`).
