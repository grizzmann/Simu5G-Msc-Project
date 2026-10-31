package simu5g.test.moduletest.lib;

import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.node.ethernet.Eth10G;
import inet.node.inet.Router;
import inet.node.inet.StandardHost;
import simu5g.common.binder.Binder;
import simu5g.common.carrierAggregation.CarrierAggregation;
import simu5g.corenetwork.bearerConfigurator.BearerConfigurator;
import simu5g.corenetwork.coreControl.CoreControl;
import simu5g.nodes.NrUe;
import simu5g.nodes.Upf;
import simu5g.nodes.gNodeB;
import simu5g.world.radio.LteChannelControl;

// two gNBs fed by one UPF, two NR UEs
network NtnInterferenceCarrierBandsNetwork
{
    parameters:
        int numUe = default(2);
        **.cellularNic.hasSdap = default(true);
    submodules:
        channelControl: LteChannelControl;
        configurator: Ipv4NetworkConfigurator;
        binder: Binder;
        coreControl: CoreControl;
        bearerConfigurator: BearerConfigurator;
        carrierAggregation: CarrierAggregation;
        server: StandardHost;
        router: Router;
        upf: Upf;
        gnb1: gNodeB;
        gnb2: gNodeB;
        ue[numUe]: NrUe;
    connections:
        server.pppg++ <--> Eth10G <--> router.pppg++;
        router.pppg++ <--> Eth10G <--> upf.dnPppg;
        upf.pppg++ <--> Eth10G <--> gnb1.ppp;
        upf.pppg++ <--> Eth10G <--> gnb2.ppp;
}
