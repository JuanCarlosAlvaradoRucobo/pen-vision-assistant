"""
test_openai_mock.py
===================
Prueba la lógica de parseo de respuesta OpenAI sin hardware real.
Simula distintos casos de respuesta que el firmware debe manejar.

Uso:
    python tests/test_openai_mock.py
"""

import json
import unittest


def parse_openai_response(json_str: str) -> str:
    """
    Replica la lógica de parse_openai_response() del firmware.
    Extrae el primer token de la respuesta del asistente.
    """
    data = json.loads(json_str)
    choices = data.get("choices", [])
    if not choices:
        raise ValueError("Sin choices en respuesta")
    content = choices[0]["message"]["content"].strip()
    # Solo el primer token
    return content.split()[0] if content else ""


def make_mock_response(answer: str) -> str:
    return json.dumps({
        "id": "chatcmpl-test",
        "object": "chat.completion",
        "choices": [{
            "index": 0,
            "message": {
                "role": "assistant",
                "content": answer
            },
            "finish_reason": "stop"
        }],
        "usage": {"prompt_tokens": 800, "completion_tokens": 1, "total_tokens": 801}
    })


class TestOpenAIParser(unittest.TestCase):

    def test_single_letter_A(self):
        resp = make_mock_response("A")
        self.assertEqual(parse_openai_response(resp), "A")

    def test_single_letter_B(self):
        resp = make_mock_response("B")
        self.assertEqual(parse_openai_response(resp), "B")

    def test_letter_with_whitespace(self):
        resp = make_mock_response("  C  ")
        self.assertEqual(parse_openai_response(resp), "C")

    def test_numeric_answer(self):
        resp = make_mock_response("42")
        self.assertEqual(parse_openai_response(resp), "42")

    def test_answer_with_trailing_text(self):
        """El firmware debe tomar solo el primer token aunque el modelo sea verboso"""
        resp = make_mock_response("D (porque la resistencia en paralelo...)")
        self.assertEqual(parse_openai_response(resp), "D")

    def test_empty_choices_raises(self):
        bad_resp = json.dumps({"choices": []})
        with self.assertRaises(ValueError):
            parse_openai_response(bad_resp)

    def test_api_error_structure(self):
        error_resp = json.dumps({
            "error": {
                "message": "Invalid API key",
                "type": "invalid_request_error",
                "code": "invalid_api_key"
            }
        })
        with self.assertRaises((KeyError, ValueError)):
            parse_openai_response(error_resp)


class TestBase64Encoding(unittest.TestCase):
    """Verifica que la codificación Base64 de imágenes sea correcta"""

    def test_jpeg_header_preserved(self):
        import base64
        # JPEG magic bytes
        jpeg_header = bytes([0xFF, 0xD8, 0xFF, 0xE0])
        b64 = base64.b64encode(jpeg_header).decode()
        decoded = base64.b64decode(b64)
        self.assertEqual(decoded[:4], jpeg_header)

    def test_data_url_format(self):
        import base64
        fake_jpeg = b'\xFF\xD8\xFF' + b'\x00' * 100
        b64 = base64.b64encode(fake_jpeg).decode()
        data_url = f"data:image/jpeg;base64,{b64}"
        self.assertTrue(data_url.startswith("data:image/jpeg;base64,"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
