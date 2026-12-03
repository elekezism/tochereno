import { HashRouter, Route, Routes } from 'react-router-dom';
import { StoreProvider } from './data/store';
import { ToastProvider } from './components/ui';
import { SyncProvider } from './sync/SyncProvider';
import Layout from './components/Layout';
import Studio from './pages/Studio';
import Planner from './pages/Planner';
import Projects from './pages/Projects';
import ProjectDetail from './pages/ProjectDetail';
import Tasks from './pages/Tasks';
import Estimates from './pages/Estimates';
import EstimateDetail from './pages/EstimateDetail';
import Invoices from './pages/Invoices';
import InvoiceDetail from './pages/InvoiceDetail';
import Costs from './pages/Costs';
import Clients from './pages/Clients';
import ClientDetail from './pages/ClientDetail';
import Team from './pages/Team';
import Reports from './pages/Reports';
import Settings from './pages/Settings';
import Search from './pages/Search';
import { PageHeader } from './components/ui';

// HashRouter so the built app works from any static host or sub-folder.
export default function App() {
  return (
    <StoreProvider>
      <ToastProvider>
        <SyncProvider>
        <HashRouter>
          <Routes>
            <Route element={<Layout />}>
              <Route index element={<Studio />} />
              <Route path="planner" element={<Planner />} />
              <Route path="projects" element={<Projects />} />
              <Route path="projects/:id" element={<ProjectDetail />} />
              <Route path="tasks" element={<Tasks />} />
              <Route path="estimates" element={<Estimates />} />
              <Route path="estimates/:id" element={<EstimateDetail />} />
              <Route path="invoices" element={<Invoices />} />
              <Route path="invoices/:id" element={<InvoiceDetail />} />
              <Route path="costs" element={<Costs />} />
              <Route path="clients" element={<Clients />} />
              <Route path="clients/:id" element={<ClientDetail />} />
              <Route path="team" element={<Team />} />
              <Route path="reports" element={<Reports />} />
              <Route path="settings" element={<Settings />} />
              <Route path="search" element={<Search />} />
              <Route path="*" element={<PageHeader title="Page not found" subtitle="Use the menu above to get back." />} />
            </Route>
          </Routes>
        </HashRouter>
        </SyncProvider>
      </ToastProvider>
    </StoreProvider>
  );
}
