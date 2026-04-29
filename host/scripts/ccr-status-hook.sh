#!/bin/bash
# CCR Status Hook — called by Claude Code hooks
# Usage: ccr-status-hook.sh <STATUS> [confirm_prompt]
#   STATUS: IDLE | THINKING | STREAMING | ERROR | WAITING
#   confirm_prompt: optional text shown on Cardputer confirm UI
#
# Hook config examples:
#   "Stop":       → "ccr-status-hook.sh IDLE"
#   "PreToolUse": → "ccr-status-hook.sh THINKING"
#   "UserPromptSubmit" → "ccr-status-hook.sh THINKING"
#
# For auto confirm mode on tool approval:
#   "PreToolUse" → "ccr-status-hook.sh WAITING 'Approve tool?'"

STATUS="${1:-IDLE}"
PROMPT="${2:-}"
FILE="/tmp/ccr-status.json"

if [ -n "$PROMPT" ]; then
  printf '{"status":"%s","ts":%s,"confirm":"%s"}\n' "$STATUS" "$(date +%s)" "$PROMPT" > "$FILE"
else
  printf '{"status":"%s","ts":%s}\n' "$STATUS" "$(date +%s)" > "$FILE"
fi
