package simu5g.test.moduletest.lib;

// Eight ordinary NR UEs: two per cell per carrier. No NTN channel model is
// present; the inherited network only supplies standard nodes and core wiring.
network TerrestrialInterferenceNetwork extends NtnInterferenceCarrierBandsNetwork
{
    parameters:
        numUe = 8;
}
