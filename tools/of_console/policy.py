"""Classify explicit OF words on a single command line."""

NVRAM = set("setenv $setenv set-default set-defaults nvalias nvunalias nvedit nvstore reset-nvram".split())


def denied(line, allow, approval_ref):
    words = line.lower().split()
    risks = {}
    for word in words:
        if word in NVRAM:
            risks["nvram"] = f"{word} は NVRAM 設定を変更する"
    method_words = {word.strip('"') for word in words}
    if "write-blocks" in method_words or (
            "write" in method_words and method_words.intersection({"call-method", "$call-method"})):
        risks["block-write"] = "装置への書込みメソッドを呼ぶ"
    return [reason for category, reason in risks.items()
            if category not in allow or not approval_ref.strip()]
