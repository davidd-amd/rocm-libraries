#include "bindings.hpp"

using namespace binding_example;

extern "C" double VARIANT_NAME(const Request* requests, std::size_t count, const Prepared* prepared) {
    double sum = 0.0;
    for (std::size_t index = 0; index < count; ++index) {
#if VARIANT_MASK < 8
        (void)prepared;
        sum += BindingMatrix<VARIANT_MASK>::evaluate(requests[index]);
#elif VARIANT_MASK == 8
        sum += evaluate_prepared(*prepared, requests[index].problem);
#else
        (void)requests;
        sum += prepared->cached_result;
#endif
    }
    return sum;
}
