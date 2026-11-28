import os
os.environ["MOCK_MODEL"] = "1"
from fastapi.testclient import TestClient
import app as server

c = TestClient(server.app)


def test_health_and_parse():
    with TestClient(server.app) as client:
        assert client.get("/").json()["ok"] is True
        r = client.post("/parse", json={"message": "SPENT $250 ON MATERIALS AT LOWES FOR bELINDA'S GATE"})
        assert r.status_code == 200
        assert r.json()["actions"][0]["project"] == "Belinda's gate"


def test_bad_model_output_becomes_unknown():
    r = c.post("/parse", json={"message": "garbage please"})
    assert r.json()["actions"] == [{"type": "unknown"}]


def test_validation_and_cors():
    assert c.post("/parse", json={"message": ""}).status_code == 422
    assert c.post("/parse", json={"message": "x" * 601}).status_code == 422
    r = c.options("/parse", headers={"Origin": "https://tochereno.com", "Access-Control-Request-Method": "POST"})
    assert r.headers.get("access-control-allow-origin") in ("*", "https://tochereno.com")


def test_prompt_matches_training():
    import sys, pathlib
    sys.path.insert(0, str(pathlib.Path(__file__).parent.parent / "train"))
    import common
    assert common.SYSTEM_PROMPT == server.SYSTEM_PROMPT
