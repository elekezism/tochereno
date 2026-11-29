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
| `pay_worker` | `worker`, `amount`, `days` (days the pay covers, 0.5 = half day), `kind` (`advance` for an advance / "ứng"; left out for wages), `date` |
| `query` | `topic`, plus `project` / `client` / `worker` / `period` (today, tomorrow, this_week, last_week, this_month, last_month, this_year). Topics: `projects` (report on all current jobs), `summary` (one project), `spent` (one project, or a period), `profit`, `balance` (what a **client** still owes me), `owed` (what **I** owe a worker; all crew when no worker), `unpaid` (open invoices), `income` (money in for a period), `hours`, `schedule`, `tasks`, `contact` (phone/email/address). The app resolves a name to a project, client or worker whichever field it arrives in |
| `unknown` | — (message is not something the app can do) |

A message can produce several actions ("Minh and Ravi worked full day on the gate"
→ two `log_time`).

Messages may be English, Vietnamese (with or without accents) or a mix. Honorifics are
dropped from names ("a Minh", "anh Hai" → `Minh`, `Hai`). Examples:

| message | actions |
|---|---|
| `a Minh làm nửa ngày ở Vy Auburn` | `log_time` Minh, Vy Auburn, 4 h, today |
| `tra luong a hai 7 ngay 1400` | `pay_worker` Hai, 1400, 7 days |
| `ứng a Minh 2k` | `pay_worker` Minh, 2000, kind advance |
| `mua gỗ 941 home depot cho Vy Auburn` | `add_expense` Vy Auburn, 941, Materials, Home Depot |
| `Vy trả nốt 4500` | `payment_received` client Vy, 4500 |
| `còn nợ a Minh bao nhiêu` | `query` owed, Minh |
| `how much belinda owe me` / `Vy còn nợ bao nhiêu` | `query` balance, client Belinda / Vy |
| `report current project` / `báo cáo công trình` | `query` projects |

A worker's day rate lives in the app (Team page); the model only copies numbers that are
in the message.
