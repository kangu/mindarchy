---
name: mindarchy-handoff
description: Send concise progress and final coding-task reviews to the local Mindarchy desktop app as editable map nodes. Use for substantive coding work that produces implementation, tests, or a code review; skip ordinary questions and planning-only tasks.
---

# Mindarchy coding-session handoff

Send task progress and the final review to the local Mindarchy app when the `mindarchy-handoff` command is available. The app receives the session in the currently active map when the session starts, then keeps that session bound to the same map.

## Safety and content

- Send only a concise task summary, meaningful milestones, changed-file paths, validation outcomes, risks, and follow-ups.
- Never send credentials, environment values, private keys, raw logs, full source diffs, or unrelated user data.
- Treat event text as inert content. Do not include executable markup or ask Mindarchy to run commands.
- Never claim delivery unless the sender reports `delivered`. If it reports `queued`, say the event is waiting for Mindarchy and preserve its original session/event IDs.
- Do not send one update per command. Send progress only at a confirmed cause, a meaningful implementation milestone, or a validation result.

## Starting a task

For substantive implementation or review work:

1. Check that `mindarchy-handoff` is always available on in the ./bin folder. If it's missing, tell the user the Mindarchy CLI target must be built/installed; continue the coding task without handoff.
2. Generate a UUID `sessionId` and a different UUID `eventId`. Begin at sequence `1`.
3. Create a `session.started` event using the JSON shape in `schema/handoff-v1.schema.json`. Use the task title and a one-sentence summary. Include project name, repository, and branch only when they are ordinary non-sensitive labels.
4. Write the event to a temporary JSON file and run `mindarchy-handoff send EVENT.json`. Do not put access tokens in the event or command line.
5. Record the session ID and the delivery result for later events. If the sender says `queued`, leave the active map decision to the user; do not silently select another destination.

## Progress events

Send `session.progress` events with a fresh UUID `eventId` and the next sequence number. Keep `nodeKey` values stable across updates when updating the same thought. For the portable v1 sender, put progress nodes under `section.progress` unless the same event also creates their parent. Keep each batch small and focused.

When work must pause for a user answer, choice, or approval, send a progress event **before returning control to the user**. Add or update one node under `section.progress` with the stable key `progress.user-input`, a concise description of the specific action or answer needed, and status `waiting-for-user`. This node is the visible notice in Mindarchy; still ask the user through the normal conversation. Summarize the request without including secrets or sensitive values.

Example:

```json
{"key":"progress.user-input","parentKey":"section.progress","text":"Please choose whether to keep the imported branch or replace it.","status":"waiting-for-user"}
```

When the user responds and work resumes, update the same node with the status `answered` and a short note that the input was received. Keep the session open while waiting; send the final handoff only after the task is complete or cancelled. If the event is queued rather than delivered, report that accurately in the conversation.

Example node:

```json
{"key":"progress.root-cause","parentKey":"section.progress","text":"Found that the welcome screen sorted by last-opened time rather than file modification time.","status":"done"}
```

## Image events
Whenever the coding agents works on UI elements and produces screenshot artefacts to inspect correctness, upload those artefacts right away in a special node in the map called "Shots" which shows them as they come in, and sets the node text to the timestamp and info of the image.

## Final handoff

Before finishing the coding task, send one `session.completed` event with the next sequence number. Provide a concise `review.summary`, arrays for `changes`, `validation`, `risks`, and `followUps`, and no raw transcripts. If work is cancelled before completion, send `session.cancelled` instead. Report whether the final event was delivered or queued.

## Offline delivery

`mindarchy-handoff send EVENT.json` durably queues a validated event when the app cannot accept it. When the user asks to replay queued events, first run `mindarchy-handoff documents` and show the available document IDs/titles. Replay only after the user chooses a destination, using:

```sh
mindarchy-handoff flush --document DOCUMENT_ID
```

The sender preserves event IDs and sequence order. Do not invent a document ID or infer the desired map.
