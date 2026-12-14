"""Tạo chuỗi C từ schema.sql để server chạy được ở mọi thư mục."""
import json
from pathlib import Path

sql = Path("schema.sql").read_text(encoding="utf-8")
lines = [json.dumps(line, ensure_ascii=False) for line in sql.splitlines(keepends=True)]
Path("build/schema_sql.h").write_text(
    "static const char SCHEMA_DDL[] =\n" + "\n".join(lines) + ";\n", encoding="utf-8"
)
