#pragma once

#include "Control.h"

class KeyCodeInputLayer final : public Control::ActionLayer
{
  public:
    [[nodiscard]] bool Prepare(const Control::ActionContext& context, std::string_view payload,
                               Control::KeyStroke& stroke) const override;
};
