#!/usr/bin/env bash
# One-shot OpenCode skills + token savers. Run in a TermFold shell: bash skills-setup.sh
failed=""
add() { # repo, then skill names
  repo=$1; shift
  npx -y skills add "$repo" -g -a opencode -y -s "$@" || failed="$failed $repo"
}

add addyosmani/agent-skills \
  using-agent-skills interview-me idea-refine spec-driven-development planning-and-task-breakdown \
  incremental-implementation context-engineering source-driven-development constraint-driven-development \
  test-driven-development debugging-and-error-recovery code-review-and-quality code-simplification \
  doubt-driven-development security-and-hardening performance-optimization git-workflow-and-versioning \
  ci-cd-and-automation documentation-and-adrs frontend-ui-engineering accessibility-engineering
add DietrichGebert/ponytail ponytail ponytail-review ponytail-audit
add heydamir/unslop unslop
add anthropics/skills frontend-design skill-creator
add pbakaus/impeccable impeccable
add emilkowalski/skills emil-design-eng break-ui improve-animations
add android/skills adaptive edge-to-edge jetpack-compose-performance testing-setup
add trailofbits/skills modern-cpp sharp-edges differential-review supply-chain-risk-auditor
add obra/superpowers verification-before-completion

# graphify (code map, so the agent reads fewer files)
apt-get install -y pipx curl && pipx install graphifyy && ~/.local/bin/graphify install --platform opencode || failed="$failed graphify"

# rtk (shrinks command output before the model sees it), open-source edition
curl -fsSL https://raw.githubusercontent.com/rtk-ai/rtk/refs/heads/master/install.sh | RTK_EDITION=oss sh \
  && ~/.local/bin/rtk init -g --opencode || failed="$failed rtk"

# ponytail always-on plugin (OpenCode 2 command; skill above still works without it)
opencode plugin add @dietrichgebert/ponytail || failed="$failed ponytail-plugin"

echo
[ -z "$failed" ] && echo "All done. Restart OpenCode." || echo "FAILED:$failed"
