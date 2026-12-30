assert(parse.readFileText("test.lua", "data/scripts"), "a plain name should be readable")
parse.stop()

-- this file is really there, so only the name check can refuse it
assert(not parse.readFileText("../scripts/assert.lua", "data/scripts"), "a name with .. should not be readable")
