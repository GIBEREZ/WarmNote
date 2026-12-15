#pragma once
#include "Arranger/InstrumentFit.h"

namespace FrontEnd
{
    std::string Listen(const Audio::Catalog& catalog, const Arranger::Fit& row, std::stop_token stop);
}
