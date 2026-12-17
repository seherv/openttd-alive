"""Asks an image model on OpenRouter to redraw a mockup, the step the user ran by hand for the bug farm and greenhouse:
Gemini 3.1 Flash Image by default, or Seedream 5.0 Flash, which keeps a guide's layout at about a fifth of the price.

The key comes from the OPENROUTER_KEY_FILE environment variable. Each call's cost goes to a ledger beside the outputs,
and a call that would leave the key's live credit under CREDIT_FLOOR_USD is refused.
"""
import base64
import json
import os
from io import BytesIO
from pathlib import Path

import httpx
from PIL import Image

GEMINI = "google/gemini-3.1-flash-image"
SEEDREAM = "bytedance-seed/seedream-5-0-flash"
URL = "https://openrouter.ai/api/v1/chat/completions"
KEY_URL = "https://openrouter.ai/api/v1/key"
CREDITS_URL = "https://openrouter.ai/api/v1/credits"
# OpenRouter refuses image requests with under 1 USD left, so stop with room to spare.
CREDIT_FLOOR_USD = 1.5
# What a picture cost so far at each size, booked when a reply leaves out its cost and taken as the next one's estimate.
FALLBACK_COST_USD = {"1K": 0.07, "2K": 0.105}
# Seedream bills one price a picture and draws one size per aspect, 2560x1440 at 16:9, whatever size is asked.
SEEDREAM_COST_USD = 0.018


class NoPicture(RuntimeError):
	"""A paid reply that came back with words only."""


def request(model: str, content: list[dict], aspect: str, size: str) -> tuple[dict, float]:
	"""The chat completions body for the model and the cost booked when its reply leaves the cost out. Seedream takes
	no resolution and answers in pictures only."""
	body: dict[str, object] = {"model": model, "messages": [{"role": "user", "content": content}], "usage": {"include": True}}
	if model == GEMINI:
		body |= {"modalities": ["image", "text"], "image_config": {"aspect_ratio": aspect, "image_size": size}}
		return body, FALLBACK_COST_USD[size]
	if model == SEEDREAM:
		body |= {"modalities": ["image"], "image_config": {"aspect_ratio": aspect}}
		return body, SEEDREAM_COST_USD
	raise ValueError(f"no request shape for {model}")


def data_url(image: Image.Image) -> str:
	buffer = BytesIO()
	image.save(buffer, "PNG")
	return "data:image/png;base64," + base64.b64encode(buffer.getvalue()).decode()


def credit_left(key: str) -> float:
	"""What the key can still spend in USD, the lower of its own limit and the account's credit. Read live from OpenRouter,
	since sessions share the key and a ledger in /tmp is lost on a restart."""
	headers = {"Authorization": f"Bearer {key}"}
	key_response = httpx.get(KEY_URL, headers=headers, timeout=30)
	key_response.raise_for_status()
	account_response = httpx.get(CREDITS_URL, headers=headers, timeout=30)
	account_response.raise_for_status()
	account = account_response.json()["data"]
	account_left = float(account["total_credits"] - account["total_usage"])
	# None for a key with no limit of its own, which spends from the account alone.
	key_left = key_response.json()["data"]["limit_remaining"]
	return account_left if key_left is None else min(account_left, float(key_left))


def redraw(prompt: str, images: list[Image.Image], out: Path, ledger: Path, aspect: str, size: str = "1K", model: str = GEMINI) -> Path:
	"""Sends the prompt with the attached images and saves the first picture the model returns.

	Args:
		prompt: What to draw, referring to the images in order.
		images: The mockup first, then any style references.
		out: Where the picture goes.
		ledger: JSON lines of past calls and their cost in USD, a log of who spent what.
		aspect: Aspect ratio of the picture, one OpenRouter accepts such as "4:3".
		size: The picture's resolution, "1K" or "2K", which Seedream ignores.
		model: GEMINI or SEEDREAM.

	Returns:
		The saved picture's path.
	"""
	content = [{"type": "text", "text": prompt}] + [{"type": "image_url", "image_url": {"url": data_url(image)}} for image in images]
	body, estimate = request(model, content, aspect, size)
	key = Path(os.environ["OPENROUTER_KEY_FILE"]).read_text().strip()
	credit = credit_left(key)
	if credit - estimate < CREDIT_FLOOR_USD:
		raise SystemExit(f"stopped: the key has {credit:.2f} USD left, too close to the {CREDIT_FLOOR_USD} USD floor")
	# Made before the paid request, so a missing folder never leaves a paid call unbooked.
	ledger.parent.mkdir(parents=True, exist_ok=True)
	out.parent.mkdir(parents=True, exist_ok=True)
	response = httpx.post(URL, headers={"Authorization": f"Bearer {key}"}, json=body, timeout=600)
	response.raise_for_status()
	reply = response.json()
	cost = reply.get("usage", {}).get("cost")
	if cost is None:
		cost = estimate
		print(f"no cost in the reply, booking {cost} USD")
	with ledger.open("a") as file:
		file.write(json.dumps({"out": out.name, "model": model, "cost": cost}) + "\n")
	pictures = reply["choices"][0]["message"].get("images", [])
	if not pictures:
		raise NoPicture(f"no picture in the reply: {reply['choices'][0]['message'].get('content')}")
	encoded = pictures[0]["image_url"]["url"].split(",", 1)[1]
	out.write_bytes(base64.b64decode(encoded))
	print(f"{out.name}: {cost:.3f} USD, {credit - cost:.2f} USD left on the key")
	return out
