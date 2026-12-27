# Prompts reference

This folder contains all major prompts used for the development of this project, for the purpose of transparency and traceability.

## Files and folders

Each subfolder contains one prompt, any attachment(s), and the responses received. There are three main files on each folder, described below, and any other files are attachments included with the initial prompt.

### `prompt.md`

This file describes the prompt sent to the AI model(s). It includes a heading section with some ancillary information about the prompt as well as the verbatim prompt text. The heading section includes:

- A main title (with date): should give a first glance of what the prompt was about.
- A brief description: up to one paragraph summarizing the intent of the prompt.
- **model**: the model to which the prompt was sent.
- **Previous context** (optional): when the prompt is a follow-up, a reference (by folder name on this repo) to the prompt and responses immediately preceeding it.
- **Thinking time**: reported thinking time, meant to provide a quick gauge on the prompt's and response's complexity relative to other prompts.
- **Commit hash** (optional): full hash of the commit on which the AI's response was integrated into this repo's code.
- **Attachments** (optional): list of file names for attachments given in the prompt.
- *separator*: A horizontal line/ruler to mark the start of the verbatim prompt text.

### `thinking.md`

This file contains a verbatim copy of the "thinking" text produced by the model. In the case of Ollama, this is retrieved from `%LOCALAPPDATA%\Ollama\db.sqlite`, `thinking` field of the `messages` table.

### `response.md`

This file contains a verbatim copy of the response text produced by the model. In the case of Ollama, this is retrieved from `%LOCALAPPDATA%\Ollama\db.sqlite`, `content` field of the `messages` table.

## Hardware used

Response times and context hard limits are strongly dependant on the hardware available, so a summary of the machine used is provided here for transparencey:

- **Platform**: Intel Z390 chipset (x86_64 / DDR4 / PCIe 3.0 x24)
- **CPU**: 9th Gen Intel Core i9 - 9900K
- **RAM**: Dual channel 64 GiB (4 modules x Kingston HyperX Fury 16 GiB 2400MHz)
- **GPU**: nVidia / Gigabyte GeForce RTX 5070 (Blackwell 2.0 GB205-300-A1 with 12 GiB GDDR7 VRAM)
