// test_predication.c - tests of `d3d11/predication` on a stand-in context
//
// A Windows program, run under Wine by run_wine_test.sh: the module needs the Direct3D 11 headers, but no device. The
// stand-in context has only the two methods the module may call, and a stand-in predicate counts its references.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/d3d11/predication.h"

static ID3D11Predicate* g_bound; // the stand-in context's predicate and its value
static BOOL g_bound_value;
static int g_sets; // SetPredication calls
static ULONG g_references = 1; // the predicate's

/// The predicate's AddRef.
///
/// @param predicate  Not used.
/// @return The references now.
static ULONG STDMETHODCALLTYPE add_reference([[maybe_unused]] ID3D11Predicate* predicate) {
    g_references++;
    return g_references;
}

/// The predicate's Release: only counts.
///
/// @param predicate  Not used.
/// @return The references left.
static ULONG STDMETHODCALLTYPE release([[maybe_unused]] ID3D11Predicate* predicate) {
    g_references--;
    return g_references;
}

/// The context's GetPredication: gives a reference, as Direct3D does.
///
/// @param context    Not used.
/// @param predicate  Receives the predicate.
/// @param value      Receives its value.
static void STDMETHODCALLTYPE get_predication([[maybe_unused]] ID3D11DeviceContext* context,
                                              ID3D11Predicate** predicate, BOOL* value) {
    *predicate = g_bound;
    *value = g_bound_value;
    if (g_bound) {
        ID3D11Predicate_AddRef(g_bound);
    }
}

/// The context's SetPredication.
///
/// @param context    Not used.
/// @param predicate  The predicate, or nullptr.
/// @param value      Its value.
static void STDMETHODCALLTYPE set_predication([[maybe_unused]] ID3D11DeviceContext* context,
                                              ID3D11Predicate* predicate, const BOOL value) {
    g_bound = predicate;
    g_bound_value = value;
    g_sets++;
}

/// Lifts and restores with and without a predicate.
///
/// @return 0 if every check passed.
int main() {
    ID3D11PredicateVtbl predicate_methods = {.AddRef = add_reference, .Release = release};
    ID3D11Predicate predicate = {.lpVtbl = &predicate_methods};
    ID3D11DeviceContextVtbl context_methods = {.GetPredication = get_predication, .SetPredication = set_predication};
    ID3D11DeviceContext context = {.lpVtbl = &context_methods};
    WSModD3D11Predication held;

    // none set: nothing is changed
    CHECK(!wsmod_d3d11_predication_lift(&context, &held));
    wsmod_d3d11_predication_restore(&context, &held);
    CHECK(g_sets == 0);

    // one set, with either value: gone in between, then back as it was, and no reference kept
    for (BOOL value = FALSE; value <= TRUE; value++) {
        g_bound = &predicate;
        g_bound_value = value;
        CHECK(wsmod_d3d11_predication_lift(&context, &held));
        CHECK(g_bound == nullptr);
        CHECK(g_references == 2);
        wsmod_d3d11_predication_restore(&context, &held);
        CHECK(g_bound == &predicate);
        CHECK(g_bound_value == value);
        CHECK(held.predicate == nullptr);
        CHECK(g_references == 1);
    }
    return check_report();
}
