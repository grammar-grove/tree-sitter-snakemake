# Python captures that come from the copied base patterns
# <- comment
def helper(path):
# <- keyword
#   ^^^^^^ function
    return len("abc") + 1
#   ^^^^^^ keyword
#          ^^^ function.builtin
#              ^^^^^ string
#                     ^ operator
#                       ^ number

rule all:
# <- keyword
#    ^^^ type
    input: helper("a")
#   ^^^^^ label
#          ^^^^^^ function
