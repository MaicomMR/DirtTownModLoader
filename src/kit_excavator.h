#pragma once
#include "kit.h"
#include <string>
#include <vector>

namespace kit::excavator {
struct Bucket {
    std::string id, display, mod, spec;
};

bool AddBucket(Bucket bucket);
const std::vector<Bucket>& Buckets();
void Init(uint8_t* image, const char* build, LogFn log);
}
