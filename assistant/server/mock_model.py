"""Stand-in for llama_cpp.Llama used by tests (MOCK_MODEL=1)."""
import json


class MockLlama:
    def create_chat_completion(self, messages, **kw):
        msg = messages[-1]["content"].lower()
        if "belinda" in msg and "$250" in msg:
            out = {"actions": [{"type": "add_expense", "project": "Belinda's gate", "amount": 250, "category": "Materials", "vendor": "Lowe's", "date": "today"}]}
        elif "garbage" in msg:
            return {"choices": [{"message": {"content": "not json at all"}}]}
        else:
            out = {"actions": [{"type": "unknown"}]}
        return {"choices": [{"message": {"content": json.dumps(out)}}]}
