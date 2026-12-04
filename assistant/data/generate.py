"""Generate synthetic training data for the TOCHE Ops assistant.

Each example is a chat message a contractor might text, paired with the exact JSON
the model must output (see ../SCHEMA.md). Names are partly random made-up words so
the model learns to COPY names from the message instead of memorising a list.

Usage:  python generate.py --out . --train 8000 --test 600
Writes train.jsonl and test.jsonl with {"message": ..., "output": {...}} per line.
"""
from __future__ import annotations

import argparse
import json
import random
import re
import unicodedata
from pathlib import Path

SYSTEM_PROMPT = "You turn a contractor's chat message into TOCHE Ops actions. Reply with JSON only."

# ---------------------------------------------------------------- vocab
FIRST_NAMES = [
    "Belinda", "Minh", "Ravi", "Lucia", "Sade", "Aiko", "Theo", "Kofi", "Marco", "Dana", "Jorge", "Priya",
    "Ollie", "Wei", "Mara", "Tuan", "Linh", "Hoang", "Nguyen", "Carlos", "Maria", "Jose", "Ahmed", "Fatima",
    "John", "Mike", "Steve", "Sarah", "Jessica", "Emily", "David", "Chris", "Tom", "Anna", "Olga", "Ivan",
    "Kenji", "Yuki", "Grace", "Ben", "Sam", "Alex", "Jordan", "Taylor", "Pedro", "Luis", "Ana", "Rosa",
    "Bao", "Duc", "Thao", "Huy", "Quang", "Kim", "Joon", "Raj", "Anil", "Deepa", "Omar", "Leila", "Noah",
    "Liam", "Emma", "Olivia", "Ava", "Mia", "Ethan", "Mason", "Logan", "Zoe", "Chloe", "Ruth", "Earl",
]
LAST_NAMES = ["Nguyen", "Tran", "Smith", "Garcia", "Patel", "Kim", "Lopez", "Brown", "Johnson", "Okafor", "Mori",
              "Brandt", "Mensah", "Ramos", "Whitfield", "Chen", "Hartley", "Rios", "Le", "Pham", "Wilson", "Moore"]
SYLLABLES = ["ka", "lo", "mi", "ren", "tor", "vee", "san", "da", "bel", "qui", "zan", "ora", "fen", "ly", "mar",
             "tess", "pho", "nik", "ula", "bryn", "cas", "dee", "ro", "wyn", "ha", "jun", "sol", "tia"]
THINGS = ["gate", "fence", "deck", "kitchen", "bathroom", "bath remodel", "roof", "basement", "shed", "patio",
          "driveway", "porch", "garage", "addition", "attic", "pergola", "siding", "windows", "floors", "stairs",
          "retaining wall", "laundry room", "master bath", "kitchen remodel", "deck repair", "roof repair",
          "fence repair", "paint job", "drywall", "adu", "sunroom", "carport", "walkway", "gutters", "remodel",
          # jobs from the TOCHE work reports
          "siding", "shower", "closet", "carpet", "upper deck", "front door", "window trims", "landscaping",
          "painting", "tv mount", "laundry floor", "accent wall", "bathtub", "shower reno", "upstairs painting"]
STREETS = ["Mill Lane", "Wren Street", "Oak Ave", "Harbourside", "Cobbler's Yard", "Elm St", "Pine Rd",
           "Maple Court", "Larkhill", "Avonvale", "5th Street", "Lakeview", "Sunset Blvd", "Hillcrest"]
# Real TOCHE clients and the "<client> <city>" way jobs are named in the books ("Vy Auburn").
BUSINESS_CLIENTS = ["Belinda", "Vy", "Vick", "Sheettal", "Ashley", "Belinda Parcells"]
CITIES = ["Auburn", "Des Moines", "Kent", "Renton", "Federal Way", "Tacoma", "Burien", "Seattle", "Tukwila"]
# Crew paid by the day; Vietnamese names written the way the team texts them.
CREW = ["Minh", "Hai", "Minh", "Hai", "Tuan", "Hoang", "Duc", "Bao", "Huy", "Quang", "Thanh", "Long", "Phuc", "Nam", "Vinh"]
HONORIFIC = ["", "", "a ", "a ", "anh ", "chú ", "em "]  # dropped from the name in the output
# message spelling(s) -> canonical vendor
VENDORS = {
    "Lowe's": ["lowes", "lowe's", "Lowes", "LOWES", "lowe’s"],
    "Home Depot": ["home depot", "the depot", "HD", "homedepot", "Home Depot"],
    "Menards": ["menards"],
    "Harbor Freight": ["harbor freight"],
    "Sherwin-Williams": ["sherwin williams", "sherwin-williams", "sherwin"],
    "Ferguson": ["ferguson"],
    "Floor & Decor": ["floor and decor", "floor & decor"],
    "Ace Hardware": ["ace", "ace hardware"],
    "Costco": ["costco"],
    "Shell": ["shell"],
    "Sunbelt Rentals": ["sunbelt", "sunbelt rentals"],
    "United Rentals": ["united rentals"],
    "City Building Dept.": ["the city", "city permit office", "building dept"],
    "Amazon": ["amazon"],
    "IKEA": ["ikea", "IKEA"],
}
# words in the message -> category
CATEGORY_WORDS = {
    "Materials": ["materials", "material", "lumber", "wood", "2x4s", "concrete", "cement", "paint", "screws",
                  "nails", "drywall", "tile", "shingles", "pavers", "gravel", "pickets", "posts", "hinges",
                  "pvc", "wire", "fittings", "trim", "insulation", "supplies", "hardware", "mulch", "grout"],
    "Equipment": ["rental", "rented a mini excavator", "rented a skid steer", "tool rental", "rented a dumpster",
                  "equipment", "rented a lift", "new drill", "saw blades", "tools"],
    "Fuel": ["gas", "fuel", "diesel", "gas for the truck"],
    "Permits": ["permit", "permits", "permit fee", "inspection fee"],
    "Subcontractor": ["the electrician", "the plumber", "drywall sub", "sub", "subcontractor", "the roofer",
                      "hvac guy", "the painter crew"],
    "Other": ["dump fee", "dumpster fee", "lunch for the crew", "parking", "misc", "cleanup"],
}
PROJECT_TYPES = {
    "Deck & outdoor": ["deck", "patio", "pergola", "fence", "gate", "porch", "walkway", "retaining wall", "carport"],
    "Kitchen & bath": ["kitchen", "bathroom", "bath remodel", "master bath", "kitchen remodel", "laundry room"],
    "Repair": ["roof repair", "deck repair", "fence repair", "gutters"],
    "Addition": ["addition", "sunroom", "attic"],
    "New build": ["adu", "shed", "garage"],
    "Renovation": ["basement", "floors", "stairs", "paint job", "drywall", "siding", "windows", "remodel", "roof", "driveway"],
}
STAGES = {
    "Lead": ["a lead", "lead"],
    "Estimating": ["estimating", "in estimating"],
    "Scheduled": ["scheduled"],
    "In progress": ["in progress", "started", "underway", "active"],
    "Punch list": ["punch list", "punchlist", "on punch list"],
    "Complete": ["complete", "done", "finished", "completed", "wrapped up"],
}
WEEKDAYS = ["mon", "tue", "wed", "thu", "fri", "sat", "sun"]
WEEKDAY_WORDS = {"mon": "monday", "tue": "tuesday", "wed": "wednesday", "thu": "thursday", "fri": "friday",
                 "sat": "saturday", "sun": "sunday"}
MONTHS = ["jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"]

R = random.Random()


def pick(xs):
    return R.choice(xs)


def maybe(p=0.5):
    return R.random() < p


def made_up_name() -> str:
    return "".join(pick(SYLLABLES) for _ in range(R.randint(2, 3))).capitalize()


def person() -> str:
    if maybe(0.25):
        return pick(CREW)
    first = made_up_name() if maybe(0.3) else pick(FIRST_NAMES)
    return f"{first} {pick(LAST_NAMES)}" if maybe(0.15) else first


VN_GIVEN = ["Nhi", "Lan", "Hoa", "Hùng", "Hung", "Tuấn", "Tuan", "Mai", "Thu", "Linh", "Phương", "Phuong", "Dũng",
            "Dung", "Hạnh", "Hanh", "Bình", "Binh", "Trang", "Nam", "Khoa", "Thảo", "Thao", "Vân", "Van", "Long", "Quân"]
CLIENT_TITLES = ["Cô", "Co", "cô", "Chị", "Chi", "chị", "Anh", "anh", "Chú", "Chu", "Bác", "Bac", "Mr", "Mrs", "Ms",
                 "Mr.", "Mrs.", "Miss", "Dr."]


def titled_client() -> str:
    """Customers are often written with a title: 'Co Nhi', 'chị Lan', 'Mr Hung'. Keep it as written."""
    t = pick(CLIENT_TITLES)
    name = pick(VN_GIVEN) if t not in ("Mr", "Mrs", "Ms", "Mr.", "Mrs.", "Miss", "Dr.") or maybe(0.5) else pick(LAST_NAMES)
    return f"{t} {name}"


def client_name() -> str:
    if maybe(0.18):
        return titled_client()
    if maybe(0.15):
        return pick(BUSINESS_CLIENTS)
    first = made_up_name() if maybe(0.3) else pick(FIRST_NAMES)
    return f"{first} {pick(LAST_NAMES)}" if maybe(0.25) else first


def project_ref():
    """Returns (canonical project name, client or None)."""
    r = R.random()
    if r < 0.5:
        c = client_name()
        owner = c.split()[0] if maybe(0.7) else c
        return f"{owner}'s {pick(THINGS)}", None  # client comes from the possessive
    if r < 0.62:
        return f"{pick(BUSINESS_CLIENTS + [client_name()]).split()[0]} {pick(CITIES)}", None  # "Vy Auburn"
    if r < 0.85:
        return f"{pick(STREETS)} {pick(THINGS)}", None
    return f"{made_up_name()} {pick(THINGS)}", None


def client_of(project: str, explicit):
    m = re.match(r"^(.+)'s ", project)
    return m.group(1) if m else explicit


# ------------------------------------------------------------- formats
def fmt_amount(n: float) -> str:
    style = R.random()
    if n >= 1000 and style < 0.12 and (n % 100 == 0):
        k = n / 1000
        return f"${k:g}k" if maybe() else f"{k:g}k"
    if style < 0.45:
        return f"${n:,.0f}" if n == int(n) else f"${n:,.2f}"
    if style < 0.6:
        return f"${n:.0f}" if n == int(n) else f"${n:.2f}"
    if style < 0.75:
        return f"{n:.0f} dollars" if n == int(n) else f"{n:.2f} dollars"
    if style < 0.85:
        return f"{n:.0f} bucks" if n == int(n) else f"${n:.2f}"
    return f"{n:.0f}" if n == int(n) else f"{n:.2f}"


def rand_amount(lo, hi, cents_p=0.2) -> float:
    n = R.uniform(lo, hi)
    if maybe(cents_p) and hi < 5000:
        return round(n, 2)
    step = pick([1, 5, 10, 50, 100]) if hi > 2000 else pick([1, 1, 5, 10])
    return float(max(step, round(n / step) * step))


def rand_date():
    """Returns (canonical date token, phrase or '' meaning omitted→today)."""
    r = R.random()
    if r < 0.35:
        return "today", pick(["today", "today", "", "this morning", "tday", "2day"])
    if r < 0.6:
        return "yesterday", pick(["yesterday", "yday", "yesterday afternoon", "last night"])
    if r < 0.8:
        d = pick(WEEKDAYS)
        return f"last_{d}", pick([f"on {WEEKDAY_WORDS[d]}", f"last {WEEKDAY_WORDS[d]}", f"{WEEKDAY_WORDS[d]}", f"on {d}"])
    m = R.randint(1, 12)
    day = R.randint(1, 28)
    phrase = pick([f"on {MONTHS[m-1]} {day}", f"on {m}/{day}", f"{MONTHS[m-1]} {day}th" if day > 3 else f"{MONTHS[m-1]} {day}"])
    return f"{m:02d}-{day:02d}", phrase


def future_date():
    r = R.random()
    if r < 0.35:
        return "tomorrow", pick(["tomorrow", "tmrw", "tomorrow morning"])
    if r < 0.5:
        return "today", pick(["today", "this afternoon", "later today"])
    if r < 0.85:
        d = pick(WEEKDAYS)
        return f"next_{d}", pick([f"on {WEEKDAY_WORDS[d]}", f"next {WEEKDAY_WORDS[d]}", f"this {WEEKDAY_WORDS[d]}", WEEKDAY_WORDS[d]])
    m, day = R.randint(1, 12), R.randint(1, 28)
    return f"{m:02d}-{day:02d}", pick([f"on {MONTHS[m-1]} {day}", f"on {m}/{day}"])


def rand_time_range():
    start_h = pick([6, 7, 7, 8, 8, 9, 10, 12, 13])
    length = pick([2, 3, 4, 4, 6, 8, 8, 9])
    end_h = min(19, start_h + length)
    sm = pick([0, 0, 0, 30])
    em = pick([0, 0, 0, 30])  # start and end minutes differ: 7am to 3:30pm = 8.5 h

    def say(h, m):
        ampm = "am" if h < 12 else "pm"
        hh = h if h <= 12 else h - 12
        base = f"{hh}" if m == 0 else f"{hh}:{m:02d}"
        return pick([f"{base}{ampm}", f"{base} {ampm}", f"{base}"]) if maybe(0.8) else f"{h:02d}:{m:02d}"

    phrase = pick([f"from {say(start_h, sm)} to {say(end_h, em)}", f"{say(start_h, sm)}-{say(end_h, em)}",
                   f"{say(start_h, sm)} to {say(end_h, em)}"])
    hours = (end_h * 60 + em - start_h * 60 - sm) / 60
    return f"{start_h:02d}:{sm:02d}", f"{end_h:02d}:{em:02d}", phrase, hours


# ------------------------------------------------------------- noise
def noisy(msg: str) -> str:
    r = R.random()
    if r < 0.12:
        msg = msg.upper()
    elif r < 0.45:
        msg = msg.lower()
    elif r < 0.5:
        msg = msg[0].lower() + msg[1:]
    if maybe(0.2):
        msg = msg.replace("'s ", "s ") if maybe(0.5) else msg.replace(" for ", " 4 ")
    if maybe(0.1):
        msg = msg.replace(",", "")
    if maybe(0.08) and len(msg) > 12:  # one swapped-letter typo away from names
        i = R.randint(1, len(msg) - 3)
        if msg[i].isalpha() and msg[i + 1].isalpha():
            msg = msg[:i] + msg[i + 1] + msg[i] + msg[i + 2:]
    if maybe(0.15):
        msg += pick([".", "!", " thx", " pls", " 👍", "  "])
    return re.sub(r"\s+", " ", msg).strip()


def say_project(p: str) -> str:
    # How people refer to a project in a text.
    if maybe(0.15):
        return p.lower()
    return p


def clean(d: dict) -> dict:
    return {k: v for k, v in d.items() if v is not None and v != ""}


# ------------------------------------------------------------- generators
def g_expense():
    project, _ = project_ref()
    cat = pick(list(CATEGORY_WORDS))
    word = pick(CATEGORY_WORDS[cat])
    vendor = pick(list(VENDORS)) if maybe(0.65) and cat != "Subcontractor" else None
    vword = pick(VENDORS[vendor]) if vendor else ""
    lo, hi = {"Materials": (12, 4800), "Equipment": (60, 1800), "Fuel": (25, 160), "Permits": (75, 1500),
              "Subcontractor": (300, 9000), "Other": (15, 600)}[cat]
    amt = rand_amount(lo, hi)
    a = fmt_amount(amt)
    dtok, dphr = rand_date()
    at = f" at {vword}" if vendor else ""
    p = say_project(project)
    templates = [
        f"spent {a} on {word}{at} for {p} {dphr}",
        f"{a} {word}{at} for {p}",
        f"bought {word}{at} {a} for {p} {dphr}",
        f"{p}: {word} {a}{at}",
        f"paid {a} for {word}{at} {dphr} - {p}",
        f"expense {a} {word} {p}{at}",
        f"add expense {a} {word}{at} to {p}",
        f"{vword or 'store'} run {a} {word} for {p}" if vendor else f"{word} for {p} cost {a}",
        f"just dropped {a} at {vword} on {word} for {p}" if vendor else f"just paid {a} for {word} on {p}",
        f"receipt: {a}{at}, {word}, {p} job",
    ]
    if vendor:  # vendor named without "at": "$380 sunbelt for Oak Ave driveway"
        templates += [f"{word} {a} {vword} for {p}", f"{a} {vword} {word} for {p} {dphr}", f"{word} {a} {vword} {p}"]
    if cat == "Subcontractor":
        templates += [f"paid {word} {a} for {p}", f"{word} invoice {a} for {p} paid {dphr}"]
    if maybe(0.18):  # no project in the message: "paid 85 for gas yesterday"
        project = None
        templates = [f"paid {a} for {word}{at} {dphr}", f"spent {a} on {word}{at} {dphr}", f"{a} {word}{at}",
                     f"{word} {a} {dphr}", f"bought {word}{at} {a} {dphr}"]
        if vendor:
            templates += [f"{vword} {a} {word}", f"{a} {vword} {word} {dphr}"]
    msg = pick(templates)
    date = dtok if dphr in msg and dphr else "today"
    return msg, [clean({"type": "add_expense", "project": project, "amount": amt, "category": cat,
                        "vendor": vendor, "date": date})]


def g_log_time():
    workers = [person() for _ in range(pick([1, 1, 1, 1, 2, 2, 3]))]
    workers = list(dict.fromkeys(workers))
    project, _ = project_ref() if maybe(0.6) else (None, None)
    dtok, dphr = rand_date()
    who = " and ".join(workers) if len(workers) <= 2 else ", ".join(workers[:-1]) + " and " + workers[-1]
    p = f" on {say_project(project)}" if project else ""
    p2 = f" at {say_project(project)}" if project else ""
    kind = R.random()
    start = end = None
    if kind < 0.35:
        hours = 8.0
        phrase = pick(["worked full day", "worked a full day", "did a full day", "full day", "worked all day", "put in a full day"])
        msg = pick([f"{who} {phrase}{p} {dphr}", f"{who} {phrase} {dphr}{p2}", f"{dphr} {who} {phrase}{p}"])
    elif kind < 0.5:
        hours = 4.0
        phrase = pick(["worked half day", "did a half day", "half day", "worked half a day"])
        msg = pick([f"{who} {phrase}{p} {dphr}", f"{dphr} {who} {phrase}{p}"])
    elif kind < 0.78:
        hours = float(pick([2, 3, 4, 5, 6, 6.5, 7, 7.5, 8, 9, 10, 11, 12]))
        h = f"{hours:g}"
        phrase = pick([f"worked {h} hours", f"worked {h} hrs", f"{h}h", f"did {h} hours", f"logged {h} hours", f"put in {h} hrs"])
        msg = pick([f"{who} {phrase}{p} {dphr}", f"{dphr} {who} {phrase}{p}", f"log {h} hours for {who}{p} {dphr}"])
    else:
        start, end, rng, hours = rand_time_range()
        hours = float(hours)
        msg = pick([f"{who} worked {rng}{p} {dphr}", f"{who} {rng}{p2} {dphr}", f"{dphr} {who} was on site {rng}{p2}"])
    date = dtok if dphr and dphr in msg else "today"
    acts = [clean({"type": "log_time", "worker": w, "project": project, "date": date, "hours": hours,
                   "start": start, "end": end}) for w in workers]
    return msg, acts


def g_booking():
    w = person()
    project, _ = project_ref()
    dtok, dphr = future_date()
    start, end, rng, _ = rand_time_range()
    title = pick([None, None, "demo", "framing", "tile", "paint", "inspection", "measure", "cleanup", "install"])
    t = f" for {title}" if title else ""
    msg = pick([
        f"book {w} on {say_project(project)} {dphr} {rng}{t}",
        f"schedule {w} at {say_project(project)} {dphr} {rng}{t}",
        f"put {w} on {say_project(project)} {dphr} {rng}{t}",
        f"{w} goes to {say_project(project)} {dphr} {rng}{t}",
        f"need {w} on {say_project(project)} {dphr} {rng}{t}",
    ])
    return msg, [clean({"type": "add_booking", "worker": w, "project": project, "date": dtok, "start": start,
                        "end": end, "title": title})]


def g_create_project():
    if maybe(0.4):
        return g_create_project_named()
    project, client = project_ref()
    client = client_of(project, client)
    explicit_client = None
    if client is None and maybe(0.6):
        explicit_client = client_name()
    value = rand_amount(2000, 250000) if maybe(0.8) else None
    v = fmt_amount(value) if value else ""
    est = pick(["estimate", "est", "quoted", "contract", "price", "budget", "value"])
    for_c = f" for {explicit_client}" if explicit_client else ""
    p = project if maybe(0.85) else project.lower()
    if value:
        msg = pick([f"new project {p}{for_c}, {est} {v}", f"new job {p}{for_c} {est} {v}",
                    f"add project {p}{for_c} {v}", f"start a new project {p}{for_c}, {est} is {v}",
                    f"create project {p}{for_c} {est} {v}", f"we got the {p} job{for_c}, {v}"])
    else:
        msg = pick([f"new project {p}{for_c}", f"add new job {p}{for_c}", f"create project {p}{for_c}"])
    return msg, [clean({"type": "create_project", "name": project, "client": explicit_client or client, "value": value})]


def g_create_project_named():
    """'create new "Concrete Foundation" for customer "Co Nhi", the cost is 5400' – a job title plus a
    separately named customer, often in quotes. Both names are copied exactly as written."""
    title = pick(THINGS)
    title = title.title() if maybe(0.6) else title
    if maybe(0.25):
        title = f"{title} {pick(['repair', 'remodel', 'install', 'replacement', 'reno', 'job'])}"
    c = client_name()
    q = maybe(0.45)
    pt, ct = (f'"{title}"', f'"{c}"') if q else (title, c)
    if q and maybe(0.3):
        ct = c  # quotes on one name only
    value = rand_amount(800, 150000) if maybe(0.85) else None
    v = fmt_amount(value) if value else ""
    who = pick(["customer ", "client ", "", "", "khách "])
    cost = pick([f", the cost is {v}", f", cost {v}", f" {v}", f", price {v}", f", contract {v}", f" giá {v}", f", total {v}"]) if value else ""
    msg = pick([
        f"create new {pt} for {who}{ct}{cost}",
        f"create new project {pt} for {who}{ct}{cost}",
        f"new project {pt} for {who}{ct}{cost}",
        f"new job for {who}{ct}: {pt}{cost}",
        f"new project for {who}{ct}, {pt}{cost}",
        f"new job for {who}{ct} - {pt}{cost}",
        f"{who}{ct} wants {pt}{cost}",
        f"add {pt} for {who}{ct}{cost}",
        f"tạo công trình {pt} cho {who}{ct}{cost}",
        f"công trình mới {pt} cho {ct}{cost}",
    ])
    msg = re.sub(r"\s+", " ", msg).strip()
    return msg, [clean({"type": "create_project", "name": title, "client": c, "value": value})]


def g_create_client():
    c = client_name()
    phone = f"({R.randint(200,999)}) {R.randint(200,999)}-{R.randint(1000,9999)}" if maybe(0.6) else None
    phone_msg = phone if not phone or maybe(0.5) else re.sub(r"[()\s-]", "", phone)
    email = f"{c.split()[0].lower()}{pick(['', '.', '_'])}{pick(['', str(R.randint(1,99))])}@{pick(['gmail.com', 'yahoo.com', 'outlook.com', 'icloud.com'])}" if maybe(0.4) else None
    address = f"{R.randint(1, 9999)} {pick(STREETS)}" if maybe(0.4) else None
    bits = [b for b in [f"phone {phone_msg}" if phone and maybe() else phone_msg, email, address] if b]
    rest = (", " + ", ".join(bits)) if bits else ""
    msg = pick([f"new client {c}{rest}", f"add client {c}{rest}", f"add customer {c}{rest}", f"{c} is a new customer{rest}"])
    return msg, [clean({"type": "create_client", "name": c, "phone": phone_msg if phone else None, "email": email, "address": address})]


def g_task():
    project, _ = project_ref() if maybe(0.8) else (None, None)
    title = pick(["order tiles", "call the inspector", "pick up permit", "order windows", "schedule dumpster",
                  "send photos to client", "buy hinges", "fix the gate latch", "order concrete", "get paint samples",
                  "confirm countertop color", "book the electrician", "return rental", "measure for cabinets"])
    assignee = person() if maybe(0.45) else None
    due, dphr = future_date() if maybe(0.6) else (None, "")
    p = f" for {say_project(project)}" if project else ""
    a = f" - {assignee}" if assignee and maybe() else (f" {assignee} to" if assignee else "")
    by = f" by {dphr.replace('on ', '')}" if due else ""
    msg = pick([f"task:{a} {title}{p}{by}", f"todo {title}{p}{by}{(' for ' + assignee) if assignee else ''}",
                f"remind{(' ' + assignee) if assignee else ' me'} to {title}{p}{by}"])
    if "remind me" in msg:
        assignee = None
    if f" for {assignee}" not in msg and assignee and assignee not in msg:
        assignee = None
    return msg, [clean({"type": "create_task", "title": title, "project": project, "assignee": assignee, "due": due})]


def g_estimate():
    project, client = project_ref()
    client = client_of(project, client) or client_name()
    amt = rand_amount(800, 120000)
    msg = pick([f"estimate for {client}: {project.split(' ', 1)[1] if ' ' in project else project} {fmt_amount(amt)}",
                f"new estimate {project} {fmt_amount(amt)}", f"quote {client} {fmt_amount(amt)} for {project}",
                f"send {client} an estimate of {fmt_amount(amt)} for {project}"])
    proj = project if project in msg else None
    title = project if proj else (project.split(" ", 1)[1] if " " in project else project)
    # Only name a client the message actually mentions (possessive counts).
    named = client if (client in msg or f"{client}'s" in msg) else None
    return msg, [clean({"type": "create_estimate", "client": named, "project": proj, "title": title, "amount": amt})]


def g_invoice():
    project, _ = project_ref()
    amt = rand_amount(500, 60000)
    note = pick([None, None, "deposit", "progress payment", "final payment", "change order"])
    n = f" {note}" if note else ""
    msg = pick([f"invoice {project} {fmt_amount(amt)}{n}", f"bill {project} {fmt_amount(amt)}{n}",
                f"send invoice for {project}{n} {fmt_amount(amt)}", f"create invoice {fmt_amount(amt)} {project}{n}"])
    return msg, [clean({"type": "create_invoice", "project": project, "amount": amt, "note": note})]


def g_payment():
    project, client = project_ref()
    who = client_of(project, client)
    amt = rand_amount(500, 60000)
    dtok, dphr = rand_date()
    use_client = who and maybe(0.4)
    subject = who if use_client else project
    msg = pick([f"{subject} paid {fmt_amount(amt)} {dphr}", f"got paid {fmt_amount(amt)} from {subject} {dphr}",
                f"received {fmt_amount(amt)} for {project} {dphr}", f"payment in: {fmt_amount(amt)} {subject}"])
    date = dtok if dphr and dphr in msg else "today"
    if project in msg:
        return msg, [clean({"type": "payment_received", "project": project, "amount": amt, "date": date})]
    return msg, [clean({"type": "payment_received", "client": subject, "amount": amt, "date": date})]


def g_stage():
    project, _ = project_ref()
    if maybe(0.3):
        pct = pick([10, 20, 25, 30, 40, 50, 60, 70, 75, 80, 90, 95])
        msg = pick([f"{project} is {pct}% done", f"{project} {pct} percent", f"set {project} progress to {pct}%"])
        return msg, [{"type": "set_progress", "project": project, "percent": pct}]
    stage = pick(list(STAGES))
    word = pick(STAGES[stage])
    msg = pick([f"{project} is {word}", f"mark {project} {word}", f"move {project} to {word}", f"{project} {word}"])
    return msg, [{"type": "set_stage", "project": project, "stage": stage}]


def g_query():
    t = R.random()
    if t < 0.3:
        project, _ = project_ref()
        msg = pick([f"how much did we spend on {project}", f"total spent {project}?", f"what's the cost so far on {project}"])
        return msg, [{"type": "query", "topic": "spent", "project": project}]
    if t < 0.55:
        w = person()
        period, phr = pick([("this_week", "this week"), ("last_week", "last week"), ("today", "today"), ("this_month", "this month")])
        msg = pick([f"how many hours did {w} work {phr}", f"{w} hours {phr}?", f"hours for {w} {phr}"])
        return msg, [{"type": "query", "topic": "hours", "worker": w, "period": period}]
    if t < 0.7:
        return pick(["who owes us money", "unpaid invoices?", "what's outstanding", "who hasn't paid"]), [{"type": "query", "topic": "unpaid"}]
    if t < 0.85:
        period, phr = pick([("today", "today"), ("this_week", "this week")])
        return pick([f"who's working {phr}", f"schedule {phr}", f"what's on {phr}"]), [{"type": "query", "topic": "schedule", "period": period}]
    project, _ = project_ref()
    return pick([f"how is {project} doing", f"status of {project}", f"{project} summary"]), [{"type": "query", "topic": "summary", "project": project}]


def g_unknown():
    return pick(["hi", "hello", "thanks", "what's the weather tomorrow", "tell me a joke", "ok", "who won the game",
                 "lol", "good morning", "what can you do", "help", "can you call my wife", "play some music",
                 "translate this to spanish", "write me a poem about decks"]), [{"type": "unknown"}]


def g_combo():
    m1, a1 = g_expense()
    m2, a2 = g_log_time()
    return f"{m1}{pick(['. ', ' and ', ', also ', '; '])}{m2}", a1 + a2


# ------------------------------------------------------------- crew pay + Vietnamese
def no_accents(s: str) -> str:
    """How many people type Vietnamese on a US keyboard: 'trả lương' -> 'tra luong'."""
    s = s.replace("đ", "d").replace("Đ", "D")
    return "".join(c for c in unicodedata.normalize("NFD", s) if unicodedata.category(c) != "Mn")


def vi(msg: str) -> str:
    return no_accents(msg) if maybe(0.45) else msg


VI_WEEKDAYS = {"mon": ["thứ 2", "thứ hai", "t2"], "tue": ["thứ 3", "thứ ba", "t3"], "wed": ["thứ 4", "thứ tư", "t4"],
               "thu": ["thứ 5", "thứ năm", "t5"], "fri": ["thứ 6", "thứ sáu", "t6"], "sat": ["thứ 7", "thứ bảy", "t7"],
               "sun": ["chủ nhật", "cn"]}


def vi_date():
    r = R.random()
    if r < 0.45:
        return "today", pick(["hôm nay", "nay", "", "", "sáng nay"])
    if r < 0.75:
        return "yesterday", pick(["hôm qua", "qua", "tối qua"])
    if r < 0.92:
        d = pick(WEEKDAYS)
        return f"last_{d}", pick([f"hôm {w}" for w in VI_WEEKDAYS[d]] + VI_WEEKDAYS[d])
    m, day = R.randint(1, 12), R.randint(1, 28)
    return f"{m:02d}-{day:02d}", pick([f"ngày {day}/{m}", f"{day}/{m}"])


def crew_member() -> str:
    return pick(CREW) if maybe(0.8) else person().split()[0]


def day_amount(days: float) -> float:
    rate = pick([200, 200, 200, 180, 220, 250, 150])
    return float(days * rate)


def g_pay():
    """Paying crew wages by the day, half days, and advances ("ứng")."""
    n_workers = pick([1, 1, 1, 1, 2])
    workers = list(dict.fromkeys(crew_member() for _ in range(n_workers)))
    parts, acts = [], []
    dtok, dphr = (rand_date() if maybe(0.3) else ("today", ""))
    for w in workers:
        h = pick(HONORIFIC)
        advance = maybe(0.25)
        days = None if advance or maybe(0.45) else pick([1, 2, 3, 4, 5, 6, 7, 10, 0.5, 1.5])
        amt = rand_amount(100, 3000) if advance else (day_amount(days) if days and maybe(0.85) else (None if days else rand_amount(100, 3000)))
        a = fmt_amount(amt) if amt else ""
        d = f"{days:g}" if days else ""
        english = maybe(0.45)
        if advance:
            t = ([f"advance {w} {a}", f"{w} advance {a}", f"gave {w} an advance of {a}", f"{w} borrowed {a}",
                  f"advanced {w} {a}"] if english else
                 [f"ứng {h}{w} {a}", f"{h}{w} ứng {a}", f"cho {h}{w} ứng {a}", f"ứng trước cho {h}{w} {a}",
                  f"{h}{w} mượn {a}"])
        elif days == 0.5:
            t = ([f"paid {w} half day {a}", f"paid {w} {a} for half a day", f"pay {w} half day"] if english else
                 [f"trả {h}{w} nửa ngày {a}", f"lương nửa ngày {h}{w} {a}", f"trả {h}{w} nửa ngày"])
        elif days:
            t = ([f"paid {w} {a} for {d} days", f"paid {w} for {d} days {a}", f"pay {w} {d} days {a}",
                  f"paid {w} {d} days", f"{w} wages {d} days {a}", f"gave {w} {a} for {d} days work"] if english else
                 [f"trả lương {h}{w} {d} ngày {a}", f"trả tiền lương {h}{w} {d} ngày {a}", f"lương {h}{w} {d} ngày {a}",
                  f"trả thêm lương {d} ngày {a} {h}{w}", f"trả {h}{w} {d} ngày", f"trả lương {h}{w} {d} ngày"])
        else:
            t = ([f"paid {w} {a}", f"pay {w} {a}", f"gave {w} {a} wages", f"{w} wages {a}", f"paid {w} {a} wages"] if english else
                 [f"trả lương {h}{w} {a}", f"lương {h}{w} {a}", f"trả {h}{w} {a}", f"trả tiền {h}{w} {a}", f"luong a {w} {a}"])
        msg = re.sub(r"\s+", " ", pick(t)).strip()
        parts.append(msg if english else vi(msg))
        has_days = days is not None and bool(re.search(rf"(^|\s){re.escape(d)} (days?|ngày)|half|nửa", msg))
        acts.append(clean({"type": "pay_worker", "worker": w, "amount": amt if a and a in msg else None,
                           "days": days if has_days else None, "kind": "advance" if advance else None, "date": None}))
    msg = pick([" and ", ", ", " và ", "; "]).join(parts)
    if dphr and maybe(0.7):
        msg = f"{msg} {dphr}" if maybe() else f"{dphr} {msg}"
        date = dtok
    else:
        date = "today"
    for x in acts:
        x["date"] = date
    if any("amount" not in x and "days" not in x for x in acts):
        return g_pay()  # nothing to record
    return msg, acts


def g_vi_time():
    workers = list(dict.fromkeys(crew_member() for _ in range(pick([1, 1, 1, 2, 2, 3]))))
    hons = [pick(HONORIFIC) for _ in workers]
    who = pick([" với ", " và ", " + ", ", "]).join(f"{h}{w}" for h, w in zip(hons, workers))
    project, _ = project_ref() if maybe(0.6) else (None, None)
    p = f" {pick(['ở', 'cho', 'bên', 'job', 'tại'])} {say_project(project)}" if project else ""
    dtok, dphr = vi_date()
    k = R.random()
    if k < 0.45:
        hours, ph = 8.0, pick(["làm cả ngày", "làm full ngày", "làm 1 ngày", "đi làm cả ngày", "làm full day", "làm nguyên ngày"])
    elif k < 0.75:
        hours, ph = 4.0, pick(["làm nửa ngày", "làm half day", "làm 1 buổi", "làm nửa buổi", "làm buổi sáng"])
    else:
        hours = float(pick([2, 3, 5, 6, 7, 9, 10]))
        ph = pick([f"làm {hours:g} tiếng", f"làm {hours:g} giờ", f"làm {hours:g}h"])
    msg = pick([f"{dphr} {who} {ph}{p}", f"{who} {ph}{p} {dphr}", f"{who} {dphr} {ph}{p}"])
    msg = re.sub(r"\s+", " ", msg).strip()
    date = dtok if dphr else "today"
    return vi(msg), [clean({"type": "log_time", "worker": w, "project": project, "date": date, "hours": hours}) for w in workers]


VI_EXPENSE = {
    "Materials": ["mua gỗ", "mua đồ", "mua tape", "mua gutter", "mua soffit", "mua sơn", "mua xi măng", "mua ốc vít",
                  "mua bidet", "mua gạch", "mua đinh", "mua vật liệu", "mua siding", "mua thảm", "mua keo"],
    "Equipment": ["thuê dumpster", "thuê máy", "mua máy khoan", "thuê máy xúc", "mua lưỡi cưa"],
    "Fuel": ["đổ xăng", "tiền xăng", "xăng xe"],
    "Other": ["đổ rác", "tiền đổ rác", "ăn trưa cho thợ", "gửi xe"],
    "Permits": ["tiền giấy phép", "phí permit", "phí inspection"],
    "Subcontractor": ["trả thợ điện", "trả thợ ống nước", "trả thợ sơn", "thuê thợ ngoài"],
}


def g_vi_expense():
    cat = pick(list(VI_EXPENSE))
    item = pick(VI_EXPENSE[cat])
    vendor = pick(["Home Depot", "Lowe's", "IKEA", "Menards", "Costco"]) if maybe(0.55) and cat in ("Materials", "Equipment") else None
    vword = pick(VENDORS[vendor]) if vendor else ""
    v = f" {pick(['', 'ở ', 'tại '])}{vword}" if vendor else ""
    lo, hi = {"Materials": (15, 3000), "Equipment": (60, 900), "Fuel": (25, 160), "Permits": (75, 1500),
              "Subcontractor": (300, 6000), "Other": (15, 500)}[cat]
    amt = rand_amount(lo, hi)
    a = fmt_amount(amt)
    project, _ = project_ref() if maybe(0.7) else (None, None)
    p = f" {pick(['cho', 'job', 'ở', 'bên'])} {say_project(project)}" if project else ""
    dtok, dphr = vi_date()
    msg = pick([f"{item}{v} {a}{p} {dphr}", f"{dphr} {item} {a}{v}{p}", f"{item} {a}{v}{p}",
                f"{project}: {item} {a}{v}" if project else f"{item} hết {a}{v}", f"chi {a} {item.replace('mua ', '')}{v}{p}"])
    msg = re.sub(r"\s+", " ", msg).strip()
    date = dtok if dphr and dphr in msg else "today"
    return vi(msg), [clean({"type": "add_expense", "project": project, "amount": amt, "category": cat, "vendor": vendor, "date": date})]


def g_vi_payment():
    c = pick(BUSINESS_CLIENTS + [client_name(), client_name()]).split()[0]
    amt = rand_amount(500, 15000)
    a = fmt_amount(amt)
    dtok, dphr = vi_date()
    msg = pick([f"{c} trả {a}", f"{c} trả nốt {a}", f"{c} trả lần 2 {a}", f"{c} đặt cọc {a}", f"{c} deposit {a}",
                f"nhận {a} từ {c}", f"{c} chuyển {a}", f"{c} pay {a}", f"{c} gửi {a}"])
    msg = re.sub(r"\s+", " ", f"{msg} {dphr}").strip()
    date = dtok if dphr else "today"
    return vi(msg), [{"type": "payment_received", "client": c, "amount": amt, "date": date}]


def g_owed():
    if maybe(0.2):
        return vi(pick(["what do I owe the crew", "who do I still need to pay", "còn nợ lương ai", "crew pay owed",
                        "con no luong ai", "ai chưa được trả lương"])), [{"type": "query", "topic": "owed"}]
    w, h = crew_member(), pick(HONORIFIC)
    msg = pick([f"how much do I owe {w}", f"what do we owe {w}", f"{w} balance", f"how much is {w} owed",
                f"còn nợ {h}{w} bao nhiêu", f"{h}{w} còn bao nhiêu tiền lương", f"tính lương {h}{w}",
                f"nợ {h}{w} bao nhiêu"])
    return (msg if msg.isascii() else vi(msg)), [{"type": "query", "topic": "owed", "worker": w}]


PERIODS = [("today", "today", "hôm nay"), ("this_week", "this week", "tuần này"), ("last_week", "last week", "tuần trước"),
           ("this_month", "this month", "tháng này"), ("last_month", "last month", "tháng trước"), ("this_year", "this year", "năm nay")]


def any_client():
    return pick(BUSINESS_CLIENTS) if maybe(0.5) else client_name().split()[0]


def g_questions():
    """Questions the office asks. The direction of "owe" decides the topic:
    a client owes ME → balance (client); I owe a worker → owed (worker)."""
    t = R.random()
    if t < 0.22:  # client still owes us
        c = any_client()
        msg = pick([f"how much does {c} owe me", f"how much {c} owe me", f"how much {c} owe us", f"what does {c} still owe",
                    f"how much is {c} still owing", f"{c} balance owing", f"has {c} paid everything", f"is {c} paid up",
                    f"how much left for {c} to pay", f"{c} còn nợ bao nhiêu", f"{c} còn thiếu bao nhiêu", f"{c} trả hết chưa",
                    f"{c} còn bao nhiêu chưa trả", f"{c} owe me how much", f"what's {c}'s balance"])
        return (msg if msg.isascii() else vi(msg)), [{"type": "query", "topic": "balance", "client": c}]
    if t < 0.38:  # overview of current jobs
        msg = pick(["report current projects", "report current project", "current projects", "project report",
                    "what jobs are we working on", "what projects are going on", "how are the jobs going", "active jobs",
                    "status of all projects", "list projects", "give me a report", "business report", "how's business",
                    "overview", "báo cáo công trình", "công trình đang làm", "các công trình hiện tại", "bao cao du an",
                    "what are we working on right now", "job list", "show me all the jobs", "report"])
        return (msg if msg.isascii() else vi(msg)), [{"type": "query", "topic": "projects"}]
    if t < 0.5:  # profit
        project, _ = project_ref()
        msg = pick([f"how much did we make on {project}", f"profit on {project}", f"margin {project}", f"are we making money on {project}",
                    f"{project} profit", f"lời bao nhiêu {project}", f"{project} lãi bao nhiêu", f"what's the profit for {project}"])
        return (msg if msg.isascii() else vi(msg)), [{"type": "query", "topic": "profit", "project": project}]
    if t < 0.6:  # spending for a period, no project
        period, en, vn = pick(PERIODS)
        msg = pick([f"how much did we spend {en}", f"total expenses {en}", f"spending {en}", f"what did we spend {en}",
                    f"{vn} chi bao nhiêu", f"tổng chi phí {vn}", f"{vn} tiêu hết bao nhiêu"])
        return (msg if msg.isascii() else vi(msg)), [{"type": "query", "topic": "spent", "period": period}]
    if t < 0.7:  # money in
        period, en, vn = pick(PERIODS)
        msg = pick([f"how much came in {en}", f"income {en}", f"how much did we get paid {en}", f"payments received {en}",
                    f"{vn} thu được bao nhiêu", f"{vn} nhận bao nhiêu tiền"])
        return (msg if msg.isascii() else vi(msg)), [{"type": "query", "topic": "income", "period": period}]
    if t < 0.8:  # tasks
        if maybe(0.5):
            return vi(pick(["open tasks", "what's on the to do list", "what do we need to do", "tasks left", "to-do",
                            "việc cần làm", "còn việc gì", "what's left to do"])), [{"type": "query", "topic": "tasks"}]
        project, _ = project_ref()
        return pick([f"what's left on {project}", f"tasks for {project}", f"to do list {project}", f"còn việc gì ở {project}"]), \
            [{"type": "query", "topic": "tasks", "project": project}]
    if t < 0.88:  # contact details
        c = any_client()
        msg = pick([f"{c}'s phone", f"{c} phone number", f"what's {c}'s number", f"{c} email", f"{c} address",
                    f"how do I reach {c}", f"số điện thoại {c}", f"địa chỉ {c}"])
        return (msg if msg.isascii() else vi(msg)), [{"type": "query", "topic": "contact", "client": c}]
    if t < 0.94:  # report on one project / client
        project, _ = project_ref()
        msg = pick([f"report {project}", f"{project} report", f"how's {project} going", f"update on {project}",
                    f"where are we on {project}", f"báo cáo {project}", f"{project} tới đâu rồi"])
        return (msg if msg.isascii() else vi(msg)), [{"type": "query", "topic": "summary", "project": project}]
    # schedule for one worker
    w = crew_member() if maybe(0.5) else person()
    period, phr = pick([("today", "today"), ("tomorrow", "tomorrow"), ("this_week", "this week")])
    return pick([f"where is {w} {phr}", f"what's {w} doing {phr}", f"{w} schedule {phr}"]), \
        [{"type": "query", "topic": "schedule", "worker": w, "period": period}]


GENERATORS = [(g_questions, 12),(g_expense, 22), (g_log_time, 18), (g_booking, 7), (g_create_project, 8), (g_create_client, 4),
              (g_task, 5), (g_estimate, 4), (g_invoice, 3), (g_payment, 4), (g_stage, 4), (g_query, 6),
              (g_unknown, 5), (g_combo, 4),
              (g_pay, 9), (g_vi_time, 7), (g_vi_expense, 7), (g_vi_payment, 3), (g_owed, 3)]


# Fields whose value must be visible in the message (others are canonical labels).
COPIED_FIELDS = ("project", "worker", "client", "name", "assignee", "title", "note", "email", "address")


def squash(s: str) -> str:
    s = unicodedata.normalize("NFD", s.lower().replace("đ", "d"))
    return re.sub(r"[^a-z0-9]", "", "".join(ch for ch in s if unicodedata.category(ch) != "Mn"))


def grounded(msg: str, actions: list) -> bool:
    m = squash(msg)
    for a in actions:
        for f in COPIED_FIELDS:
            v = a.get(f)
            if isinstance(v, str) and squash(v) not in m and squash(v.replace("'s ", " ")) not in m:
                return False
    return True


def example():
    gens, weights = zip(*GENERATORS)
    while True:
        msg, actions = R.choices(gens, weights)[0]()
        if grounded(msg, actions):
            # Typos only outside names: a typo inside a name with the correct spelling as the answer
            # teaches the model to "fix" names it doesn't know (it turned "Co Nhi" into "Cinh").
            for _ in range(6):
                n = noisy(msg)
                if grounded(n, actions):
                    return {"message": n, "output": {"actions": actions}}
            return {"message": msg, "output": {"actions": actions}}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(Path(__file__).parent))
    ap.add_argument("--train", type=int, default=12000)
    ap.add_argument("--test", type=int, default=600)
    ap.add_argument("--seed", type=int, default=7)
    args = ap.parse_args()
    out = Path(args.out)
    for name, n, seed in [("train", args.train, args.seed), ("test", args.test, args.seed + 1000)]:
        R.seed(seed)
        seen, rows = set(), []
        while len(rows) < n:
            ex = example()
            if ex["message"] in seen:
                continue
            seen.add(ex["message"])
            rows.append(ex)
        with open(out / f"{name}.jsonl", "w", encoding="utf-8") as f:
            for r in rows:
                f.write(json.dumps(r, ensure_ascii=False) + "\n")
        print(f"wrote {len(rows)} examples to {out / (name + '.jsonl')}")


if __name__ == "__main__":
    main()
