// Template for python/src/bind_<snake_name>.cpp. Pattern copied from bind_servo_actuator.cpp.
// Also: declare bind_<snake_name> in bindings.h, call it in module.cpp, export in __init__.py.
#include <pybind11/pybind11.h>

#include "bindings.h"
#include "td/<layer>/<Type>.h"

namespace py = pybind11;

void bind_<snake_name>(py::module_& m) {
    py::class_<Type>(m, "<Type>",
                     "One-line description.\n"
                     "Angles are radians, times are seconds.")
        .def(py::init<>())

        // Configuration: writable.
        // .def_readwrite("some_param", &Type::someParam, "Meaning [unit].")

        // State: read-only, so Python cannot bypass invariants.
        // .def_readonly("some_state", &Type::someState, "Meaning [unit].")

        // Methods: snake_case names.
        // .def("update", &Type::update, py::arg("dt"), "Advance by dt [s].")
        ;
}
