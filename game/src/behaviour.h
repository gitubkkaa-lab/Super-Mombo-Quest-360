// The game's own scripts, ported to C++, register here under their Unity class name; the scene loader makes them
// for the components that name them.
#pragma once

#include <functional>

#include "components.h"
#include "physics.h"

namespace mq {

using BehaviourFactory = std::unique_ptr<Component> (*)();
void register_behaviour(const char *name, BehaviourFactory factory);
std::unique_ptr<Component> create_behaviour(const std::string &name);

template <class T> struct BehaviourRegistration {
	explicit BehaviourRegistration(const char *name)
	{
		register_behaviour(name, []() -> std::unique_ptr<Component> { return std::make_unique<T>(); });
	}
};

#define MQ_BEHAVIOUR(Class, UnityName) static ::mq::BehaviourRegistration<Class> mq_reg_##Class(UnityName)

// A behaviour's copy for Instantiate: the derived class's own copy constructor.
#define MQ_CLONE(Class)                                                                                               \
	std::unique_ptr<Component> clone() const override { return std::make_unique<Class>(*this); }

} // namespace mq
