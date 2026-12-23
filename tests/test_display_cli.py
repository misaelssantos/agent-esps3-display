"""Testes dos clientes da skill (display.py e display.sh) contra um servidor local."""
import json, os, re, shutil, subprocess, sys, tempfile, threading, unittest
from http.server import BaseHTTPRequestHandler, HTTPServer

SCRIPTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "skills", "agent-display", "scripts")
STATUS = ('{"agentes":[{"estado":"feliz","alvo":"","harness":"claude","agente":"default"}],'
          '"estado":"fora_do_ar","alvo":"","harness":"","agente":"","estados":["ocioso","feliz"]}')


class Handler(BaseHTTPRequestHandler):
    def _reply(self):
        self.send_response(200)
        self.send_header("Content-Length", str(len(STATUS)))
        self.end_headers()
        self.wfile.write(STATUS.encode())

    def do_GET(self):
        self._reply()

    def do_POST(self):
        self.server.bodies.append(json.loads(self.rfile.read(int(self.headers["Content-Length"]))))
        self._reply()

    def log_message(self, *args):
        pass


class Cli:
    command = None

    def setUp(self):
        self.server = HTTPServer(("127.0.0.1", 0), Handler)
        self.server.bodies = []
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.tmp = tempfile.mkdtemp()  # não mexe no cache de IP do usuário

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        shutil.rmtree(self.tmp)

    def run_cli(self, *args, **extra):
        env = {k: v for k, v in os.environ.items() if not k.startswith("AGENT_DISPLAY_")}
        env.update(TMP=self.tmp, TEMP=self.tmp, TMPDIR=self.tmp.replace("\\", "/"),
                   AGENT_DISPLAY_URL="http://127.0.0.1:%d" % self.server.server_port, **extra)
        return subprocess.run(self.command + list(args), env=env, capture_output=True, text=True, timeout=30)

    def assert_sends(self, expected, *args, **extra):
        result = self.run_cli(*args, **extra)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.server.bodies, [expected])

    def test_without_identity_sends_only_the_state(self):
        self.assert_sends({"estado": "feliz"}, "feliz")

    def test_options_before_the_state(self):
        self.assert_sends({"estado": "feliz", "harness": "claude", "agente": "default"},
                          "--harness", "claude", "--agente", "default", "feliz")

    def test_options_after_the_target(self):
        self.assert_sends({"estado": "erro", "alvo": "api x", "agente": "agente pessoal"},
                          "erro", "api x", "--agente", "agente pessoal")

    def test_quotes_are_escaped(self):  # pelo ambiente: o Windows altera aspas nos argumentos do sh
        self.assert_sends({"estado": "feliz", "agente": 'a"b\\c'}, "feliz", AGENT_DISPLAY_AGENT='a"b\\c')

    def test_option_wins_over_environment(self):
        self.assert_sends({"estado": "feliz", "harness": "hermes-agent", "agente": "outro"},
                          "feliz", "--agente", "outro",
                          AGENT_DISPLAY_HARNESS="hermes-agent", AGENT_DISPLAY_AGENT="marketing")

    def test_empty_identity_is_not_sent(self):
        self.assert_sends({"estado": "feliz"}, "feliz", "--agente", "", AGENT_DISPLAY_HARNESS="")

    def test_status_prints_the_agent_on_screen(self):
        result = self.run_cli("status")
        self.assertEqual((result.returncode, result.stdout.strip()), (0, "fora_do_ar"))

    def test_option_without_value_is_an_error(self):
        result = self.run_cli("feliz", "--harness")
        self.assertEqual((result.returncode, self.server.bodies), (2, []))


class PythonCli(Cli, unittest.TestCase):
    command = [sys.executable, os.path.join(SCRIPTS, "display.py")]


@unittest.skipUnless(shutil.which("sh") and shutil.which("curl"), "precisa de sh e curl")
class ShellCli(Cli, unittest.TestCase):
    command = [shutil.which("sh") or "sh", os.path.join(SCRIPTS, "display.sh").replace("\\", "/")]


class SkillExamples(unittest.TestCase):
    def test_every_state_example_identifies_the_agent(self):
        with open(os.path.join(SCRIPTS, "..", "SKILL.md"), encoding="utf-8") as f:
            blocks = re.findall(r"```(?:bash|powershell)\n(.*?)```", f.read(), re.S)
        commands = [c for b in blocks for c in re.sub(r"[\\`]\n", " ", b).splitlines()]
        examples = [c for c in commands if '"estado":' in c
                    or re.search(r"display\.(py|sh) (?!imagem|status)", c)]
        self.assertGreater(len(examples), 5)
        self.assertEqual([c for c in examples if "harness" not in c or "agente" not in c], [])


if __name__ == "__main__":
    unittest.main()
