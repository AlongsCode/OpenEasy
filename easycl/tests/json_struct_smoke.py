"""Run a compiled json_struct_attrs_demo and check its observable results."""
import json
import subprocess
import sys


def main(command):
    if not command:
        sys.exit("usage: json_struct_smoke.py PROGRAM [ARG ...]")
    result = subprocess.run(command, input=b"\n", stdout=subprocess.PIPE,
                            check=True, timeout=30)
    try:
        output = result.stdout.decode("utf-8")
    except UnicodeDecodeError:
        output = result.stdout.decode("gbk")

    marker = "[1] JSON输出="
    if marker not in output:
        sys.exit(f"Missing {marker!r} in {output!r}")
    data, _ = json.JSONDecoder().raw_decode(output.split(marker, 1)[1])
    expected = {
        "user_name": "张三", "age": 28, "level": 7, "active": True,
        "address": {"city": "大连", "zip": 116001}, "scores": [90, 95, 100],
    }
    if data != expected or data["active"] is not True:
        sys.exit(f"Unexpected serialized object: {data!r}")
    for message in (
        "[1] 序列化成功=真",
        "[2] 反序列化成功=真 姓名=李四 密码=kept_secret 年龄=35",
        "[2] 等级=7 启用=真 城市=北京 邮编=116001 分数=90,99,100",
        "[3] 缺必填字段返回=假 错误=缺少必填 JSON 字段: user_name",
    ):
        if message not in output:
            sys.exit(f"Missing {message!r} in {output!r}")
    print("JSON struct smoke test passed")


if __name__ == "__main__":
    main(sys.argv[1:])
