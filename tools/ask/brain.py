"""Asks Claude for a sound. The key comes from the environment (ANTHROPIC_API_KEY, see ask.py)."""
import json

import anthropic

from sound import built, DEFAULTS, described, guide

MODEL = "claude-opus-5-6"
PRICE = {"input_tokens": 4.0, "output_tokens": 20.0, "cache_creation_input_tokens": 5.0, "cache_read_input_tokens": .2}   # $ a million
SCHEMA = {
    "type": "object", "additionalProperties": False, "required": ["name", "about", "start", "settings"],
    "properties": {
        "name": {"type": "string", "description": "The sound's name: 1 to 24 letters, digits and spaces"},
        "about": {"type": "string", "description": "One or two short plain sentences for the player: what it sounds like and what makes it so"},
        "start": {"type": "string", "enum": ["defaults", "current"], "description": "current: a change to the sound that is on the channel. defaults: a new sound"},
        "settings": {"type": "array", "items": {
            "type": "object", "additionalProperties": False, "required": ["name", "value"],
            "properties": {"name": {"type": "string"}, "value": {"type": "string"}}}},
    },
}
SYSTEM = """You make sounds for a small hardware synthesizer. The player asks for a sound in their own words, often dictated, so allow for misheard words. You answer with settings, which go onto the channel they are playing at once.

Give only the settings that differ from where you start: the defaults for a new sound, or the sound on the channel now when they ask for a change to it ("darker", "a bit more bite", "less reverb"). For a change, move what the change needs and leave the rest alone.

A value is a number in the unit shown, without the unit, or one of the listed choices word for word.

- mode picks the kind of voice. Oscillator, Mix and Unison settings act in Analog; Wavetable uses its table instead of the oscillators' waves; FM uses the four operators (an algorithm such as 4>3>2>1 reads: 4 modulates 3, and so on; the last ones are heard); Pluck is a plucked string. Use Sampler, Drum kit and the User tables only if the channel already does, because they need samples you cannot see.
- An effect is heard when it stands in a slot (fx1 to fx6, in order) and its own switch is On.
- The filter and its envelope, the amp envelope, the LFOs and the matrix act in every mode.
- Up to 24 notes sound at once on a small processor, and chords are common: use unison of 3 or 4 and more than three or four effects only where the sound needs them.
- Keep it about as loud as the built-in sounds, and keep feedback and resonance short of howling unless they ask for that.

The settings:
{settings}

The built-in sounds, as what differs from the defaults, to show what works on this synth:
{sounds}"""


class NoAnswer(Exception):
    """str() is for the player; cost is what was spent all the same."""
    def __init__(self, text, cost=0.0):
        super().__init__(text)
        self.cost = cost


def cost_of(usage):
    return sum((getattr(usage, k, None) or 0) * price for k, price in PRICE.items()) / 1e6


class Brain:
    def __init__(self, client=None):
        self.client = client or anthropic.Anthropic(timeout=180)
        settings, sounds = guide()
        self.system = [{"type": "text", "text": SYSTEM.replace("{settings}", settings).replace("{sounds}", sounds), "cache_control": {"type": "ephemeral"}}]

    def sound(self, text, current, before=(), not_like=None):
        """A sound for the player's words. before: their last requests and what came of them; not_like: a sound to
        differ from (Another). Returns name, about, the whole sound's values, and the cost in dollars."""
        parts = []
        if before:
            parts.append("Earlier on this channel:\n" + "\n".join(f'- "{a["text"]}": {a["name"]}, {a["status"]}' for a in before))
        parts.append("On the channel now: " + (described(current) or "the defaults"))
        if not_like:
            parts.append(f"You already answered this with {not_like['name']}: {described(not_like['values'])}\nThe player wants another take on the same request, clearly different from that one.")
        parts.append("The player asks: " + text)
        messages = [{"role": "user", "content": "\n\n".join(parts)}]
        cost = 0.0
        if not (self.client.api_key or self.client.auth_token):
            raise NoAnswer("There is no API key on the VM yet.")
        for _ in range(2):   # the second time with what was wrong
            reply = self._ask(messages, cost)
            cost += cost_of(reply.usage)
            if reply.stop_reason != "end_turn":
                why = {"refusal": "Claude declined that one. Try other words.", "max_tokens": "The answer got too long. Try a simpler request."}
                raise NoAnswer(why.get(reply.stop_reason, "Claude's answer was not usable. Ask again."), cost)
            answer = json.loads([b.text for b in reply.content if b.type == "text"][-1])
            values, wrong = built(answer["settings"], current if answer["start"] == "current" else DEFAULTS)
            if not wrong:
                return answer["name"], answer["about"], values, cost
            messages += [{"role": "assistant", "content": reply.content},
                         {"role": "user", "content": "These settings do not exist as you wrote them:\n" + "\n".join(wrong) + "\nGive the whole answer again with that put right."}]
        raise NoAnswer("Claude used settings the synth does not have. Ask again.", cost)

    def _ask(self, messages, cost):
        try:
            return self.client.beta.messages.create(
                model=MODEL, max_tokens=16000, system=self.system, messages=messages,
                output_config={"effort": "medium", "format": {"type": "json_schema", "schema": SCHEMA}},
                betas=["server-side-fallback-2026-07-01"], fallbacks="default")
        except anthropic.AuthenticationError as e:
            raise NoAnswer("The API key on the VM is not accepted.", cost) from e
        except anthropic.RateLimitError as e:
            raise NoAnswer("Claude is getting too many requests. Try again in a minute.", cost) from e
        except anthropic.APIStatusError as e:
            print("Claude API:", e.status_code, e.message, flush=True)
            raise NoAnswer("Claude could not be asked: " + e.message[:200], cost) from e
        except anthropic.APIConnectionError as e:
            raise NoAnswer("The VM cannot reach Claude. Is its internet on?", cost) from e
