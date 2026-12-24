NAMES = ["x"]
# <- definition.constant


def pick(wildcards):
#   ^ definition.function
    local = 1
    return local


class Store:
#     ^ definition.class
    def path(self):
#       ^ definition.method
        return "p"

    @property
    def size(self):
#       ^ definition.method
        return 1


module stats:
#      ^ definition.module
    snakefile:
        "stats.smk"


use rule * from stats as stats_*
#               ^ reference.module


rule every:
#    ^ definition.function
    input:
        expand("out/{name}", name=NAMES)
#       ^ reference.call


checkpoint cut:
#          ^ definition.function
    output:
        "parts"
