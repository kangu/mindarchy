import json
import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class HandoffContractTest(unittest.TestCase):
    def test_schema_defines_the_supported_event_protocol(self):
        schema = json.loads((ROOT / "schema" / "handoff-v1.schema.json").read_text())
        self.assertEqual(schema["properties"]["protocol"]["const"], "mindarchy.handoff.v1")
        self.assertEqual(set(schema["properties"]["type"]["enum"]), {
            "session.started", "session.progress", "session.completed", "session.cancelled"
        })
        self.assertEqual(schema["properties"]["nodes"]["maxItems"], 128)

    def test_schema_rejects_unknown_fields_and_requires_idempotency_fields(self):
        schema = json.loads((ROOT / "schema" / "handoff-v1.schema.json").read_text())
        self.assertFalse(schema["additionalProperties"])
        self.assertTrue({"sessionId", "eventId", "sequence"}.issubset(schema["required"]))

    def test_skill_documents_non_delivery_and_explicit_offline_destination(self):
        skill = (ROOT / "SKILL.md").read_text()
        self.assertIn("Never claim delivery unless the sender reports `delivered`", skill)
        self.assertIn("flush --document DOCUMENT_ID", skill)
        self.assertIn("Do not send one update per command", skill)


if __name__ == "__main__":
    unittest.main()
