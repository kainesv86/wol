from pathlib import Path

from SCons.Script import Import

Import("env")


def parse_dotenv(path: Path) -> dict:
    values = {}
    if not path.exists():
        return values

    for raw_line in path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            continue

        key, value = line.split("=", 1)
        key = key.strip()
        value = value.strip()

        if not key:
            continue

        if value.startswith(('"', "'")) and value.endswith(('"', "'")) and len(value) >= 2:
            value = value[1:-1]

        values[key] = value

    return values


def escape_c_string(value: str) -> str:
    return value.replace("\\", "\\\\").replace('"', '\\"')


def write_generated_header(path: Path, values: dict, wol_port: int, led_pin: int, max_devices: int) -> None:
    content = "\n".join(
        [
            "#ifndef GENERATED_ENV_CONFIG_H",
            "#define GENERATED_ENV_CONFIG_H",
            "",
            "// Auto-generated from .env by scripts/load_env.py",
            f'#define ENV_WIFI_SSID \"{escape_c_string(values["WIFI_SSID"])}\"',
            f'#define ENV_WIFI_PASSWORD \"{escape_c_string(values["WIFI_PASSWORD"])}\"',
            f'#define ENV_TELEGRAM_BOT_TOKEN \"{escape_c_string(values["TELEGRAM_BOT_TOKEN"])}\"',
            f'#define ENV_DEVICES_API_URL \"{escape_c_string(values["DEVICES_API_URL"])}\"',
            f'#define ENV_ALLOWED_GROUP_CHAT_ID \"{escape_c_string(values["ALLOWED_GROUP_CHAT_ID"])}\"',
            f"#define ENV_WOL_PORT {wol_port}",
            f"#define ENV_LED_PIN {led_pin}",
            f"#define ENV_MAX_DEVICES {max_devices}",
            "",
            "#endif",
            "",
        ]
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")


project_dir = Path(env.subst("$PROJECT_DIR"))
dotenv_values = parse_dotenv(project_dir / ".env")

required_keys = [
    "WIFI_SSID",
    "WIFI_PASSWORD",
    "TELEGRAM_BOT_TOKEN",
    "DEVICES_API_URL",
    "ALLOWED_GROUP_CHAT_ID",
]

missing = [k for k in required_keys if not dotenv_values.get(k)]
if missing:
    print("ERROR: Missing required keys in .env: " + ", ".join(missing))
    env.Exit(1)

wol_port = dotenv_values.get("WOL_PORT", "9")
led_pin = dotenv_values.get("LED_PIN", "2")
max_devices = dotenv_values.get("MAX_DEVICES", "20")

for numeric_key, numeric_value in {
    "WOL_PORT": wol_port,
    "LED_PIN": led_pin,
    "MAX_DEVICES": max_devices,
}.items():
    if not str(numeric_value).lstrip("-").isdigit():
        print(f"ERROR: {numeric_key} must be an integer in .env")
        env.Exit(1)

write_generated_header(
    project_dir / "include" / "generated_env_config.h",
    dotenv_values,
    int(wol_port),
    int(led_pin),
    int(max_devices),
)
