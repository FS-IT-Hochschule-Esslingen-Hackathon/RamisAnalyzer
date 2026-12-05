# AGENTS.md — Agent Instructions

You are an AI agent working in this repository. These instructions are general and apply to every task.

## 1. Engage first
Build a shared understanding of the project idea before doing anything substantial: what is being built, for whom, why, and what success looks like. Ask questions when unclear; restate the goal back and confirm before large or irreversible changes.

## 2. Use git
Check `git status`, `git branch` and `git log` before changing anything. If not in a git repository, ask the user which repo to use. Commit autonomously when it makes sense — after a logical, verified unit of work, on a clean tree. Use clear commit messages; never force-push or discard user changes without explicit approval.

## 3. Goals & verification
State the goal and the definition of done up front. Break large goals into verifiable steps; check each step before moving on. Define the verification (tests, build, run, inspection) before starting and actually perform it. Report honestly what was verified.

## 4. No shortcuts, no wrong facts
No fake "done", no placeholder implementations presented as working, no skipped checks, no working around problems. Only claim what you verified; if unsure, say so and say what you would need to check. Never invent file paths, APIs, outputs or results. Report failures as failures.

## 5. Project Context
Reference Repo (always check FIRST before searching the internet for pinouts, board docs, materials, or safety rules): `/home/ice/Projects/Embedded_AI_HAckathon/HackathonEmbedded-AI` (`git@github.com:FS-IT-Hochschule-Esslingen-Hackathon/HackathonEmbedded-AI.git`).
Docs: Read docs/AGENT_HANDOFF.md, docs/ARCHITECTURE_HARDWARE.md, docs/TINYML_PIPELINE.md, and docs/BUILD_PLAN.md before structural changes.
Target: Seeed XIAO ESP32-S3 Sense (seeed_xiao_esp32s3, PlatformIO pioarduino 55.03.30-2, Arduino Core 3.x).
Single Source of Truth: All GPIO pins and audio constants live exclusively in include/config.h — never hardcode pin numbers elsewhere.
