"""nmlc with badges on multi-tile houses. nml 0.9.0's house "badges" property has no multitile_function, so a 2x1 or
2x2 house fails an assert. This gives every tile of the house the same badge list, then runs nml as nmlc would.

  uvx --from nml==0.9.0 python tools/nmlc_badges.py <nmlc arguments>
"""
from nml.actions import action0properties
from nml.main import run

HOUSES = 0x07
HOUSE_BADGES = 0x24

action0properties.properties[HOUSES]["badges"] = {
	"multitile_function": lambda value, num_ids, size_bit: [value] * num_ids,
	"custom_function": lambda *values: action0properties.badge_list(HOUSE_BADGES, *values),
}

if __name__ == "__main__":
	run()
